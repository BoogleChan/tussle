// A stand-in for MiSTer_groovy + the Groovy core, for testing the client on one machine.
// Raster: fields of v_total/2 (interlaced) or v_total lines at the modeline's line rate. vcount as
// the real core reports it (1-based, frame-line numbering on interlaced). Network delay each way.
// It reports, per blit, where the header landed relative to its target field's first picture line.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
#include <cstdlib>
#include <algorithm>

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Pkt { double due; std::vector<uint8_t> d; sockaddr_in from; };

int main(int argc, char** argv) {
  const int port = argc > 1 ? atoi(argv[1]) : 32100;
  const double delay = argc > 2 ? atof(argv[2]) * 1e-3 : 0.0003;   // one way
  const int pic_start = argc > 3 ? atoi(argv[3]) : 0;               // raw field line of the first picture line
  const double run_s = argc > 4 ? atof(argv[4]) : 10;
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(s, (sockaddr*)&a, sizeof a)) { perror("bind"); return 1; }
  int big = 8 << 20; setsockopt(s, SOL_SOCKET, SO_RCVBUF, &big, sizeof big);
  fcntl(s, F_SETFL, O_NONBLOCK);

  double pclock = 0; int htotal = 0, vtotal = 0, vactive = 0, il = 0;
  double t0 = 0;
  bool lz4 = false;
  std::deque<Pkt> in, out;
  // stream state
  size_t expect = 0, got = 0; uint32_t cur_frame = 0;
  std::vector<double> errs; int late = 0, early = 0, blits = 0, incomplete = 0;
  const double start = now();
  auto raster = [&](double t, uint32_t* frame, uint16_t* vcount, bool* vblank, bool* f1, double* rawpos) {
    const double line_s = htotal / (pclock * 1e6);
    const double fl = il ? vtotal / 2.0 : vtotal;
    const double r = (t - t0) / line_s;
    const double f = std::floor(r / fl);
    const double l = r - f * fl;
    *frame = (uint32_t)f;
    const int li = (int)l;
    *vcount = (uint16_t)(il ? 2 * li + 1 + ((uint32_t)f & 1) : li + 1);
    const int act = il ? vactive / 2 : vactive;
    const int m = ((li - pic_start) % (int)std::ceil(fl) + (int)std::ceil(fl)) % (int)std::ceil(fl);
    *vblank = m >= act;
    *f1 = (uint32_t)f & 1;
    *rawpos = r;
  };
  auto ack = [&](double t, uint32_t fe, uint16_t ve, const sockaddr_in& to) {
    uint32_t fr; uint16_t vc; bool vb, f1; double rp;
    if (pclock > 0) raster(t, &fr, &vc, &vb, &f1, &rp); else { fr = 0; vc = 0; vb = false; f1 = false; }
    Pkt p; p.due = t + delay; p.from = to; p.d.resize(13);
    memcpy(&p.d[0], &fe, 4); memcpy(&p.d[4], &ve, 2); memcpy(&p.d[6], &fr, 4); memcpy(&p.d[10], &vc, 2);
    p.d[12] = (vb ? 0x10 : 0) | (f1 ? 0x20 : 0) | 0x05;
    out.push_back(p);
  };
  while (now() - start < run_s) {
    uint8_t buf[2048]; sockaddr_in from{}; socklen_t fl = sizeof from;
    int n = recvfrom(s, buf, sizeof buf, 0, (sockaddr*)&from, &fl);
    const double t = now();
    if (n > 0) { Pkt p; p.due = t + delay; p.from = from; p.d.assign(buf, buf + n); in.push_back(p); }
    while (!in.empty() && in.front().due <= now()) {
      Pkt p = in.front(); in.pop_front();
      const double ta = p.due;
      const uint8_t* d = p.d.data(); const int len = (int)p.d.size();
      if (expect && got < expect) { got += len; continue; }
      switch (d[0]) {
        case 1: printf("CLOSE\n"); break;
        case 2: lz4 = d[1]; ack(ta, 0, 0, p.from); printf("INIT lz4=%d rgb=%d\n", d[1], len > 4 ? d[4] : 0); break;
        case 3: {
          memcpy(&pclock, d + 1, 8); uint16_t v[8]; memcpy(v, d + 9, 16);
          htotal = v[3]; vactive = v[4]; vtotal = v[7]; il = d[25];
          t0 = ta;
          printf("SWITCHRES %.6f %d %d %d %d %d %d %d %d il=%d\n", pclock, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], il);
          break;
        }
        case 5: ack(ta, 0, 0, p.from); break;
        case 8: { Pkt r; r.due = ta + delay; r.from = p.from; r.d = {1}; out.push_back(r); break; }
        case 7: {
          uint32_t fr; uint16_t vs; memcpy(&fr, d + 1, 4); memcpy(&vs, d + 6, 2);
          uint32_t lz = 0; if (len >= 12) memcpy(&lz, d + 8, 4);
          if (got < expect) ++incomplete;
          const int hact = 640;  // test
          expect = lz4 ? lz : (size_t)hact * vactive * 3 / (il == 1 ? 2 : 1);
          got = 0; cur_frame = fr;
          ack(ta, fr, vs, p.from);
          // where it landed, relative to frame fr's first picture line
          const double fl2 = il ? vtotal / 2.0 : vtotal;
          uint32_t f; uint16_t vc; bool vb, f1; double rp; raster(ta, &f, &vc, &vb, &f1, &rp);
          const double pic = fr * fl2 + pic_start;
          const double e = rp - pic;   // + after the picture began (late), - before
          if (now() - start > 4) { errs.push_back(e); ++blits; if (e > 6) ++late; if (e < -fl2) ++early; }
          break;
        }
        default: printf("cmd %d len %d\n", d[0], len);
      }
    }
    while (!out.empty() && out.front().due <= now()) {
      Pkt p = out.front(); out.pop_front();
      sendto(s, p.d.data(), p.d.size(), 0, (sockaddr*)&p.from, sizeof p.from);
    }
  }
  std::sort(errs.begin(), errs.end());
  if (!errs.empty())
    printf("blits %d: header landed vs picture start (lines) min %.1f median %.1f max %.1f | late(>6) %d, a field early %d, incomplete %d\n",
           blits, errs.front(), errs[errs.size() / 2], errs.back(), late, early, incomplete);
  return 0;
}
