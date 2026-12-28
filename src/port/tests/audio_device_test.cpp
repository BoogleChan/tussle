// The sound output switched while it plays (runtime/host/audio.cpp: audio_want, audio_poll), on this PC's real devices
// and silent (volume 0). Needs two output devices plugged in. From port/ (MinGW):
//   g++ -std=c++17 -O1 -w -mavx2 -DNOMINMAX -DWIN32 -Iruntime/host -Iruntime/hle -Iruntime/ppc -Iruntime/gx -Iapp -Ithird_party
//     -Ithird_party/asio tests/audio_device_test.cpp third_party/asio/*.cpp -static -lole32 -lavrt -lwinmm -luuid -lksuser
//     -ladvapi32 -luser32 -o audio_device_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../runtime/host/audio.cpp"
#include <cstdarg>
namespace host { void log(const char* f, ...) { va_list a; va_start(a,f); std::string s; char b[600]; vsnprintf(b,600,f,a); va_end(a); s=b; if (s.find("shared format")==s.npos && s.find("gaps by")==s.npos) printf("   %s\n", b); } bool exit_requested(){return false;} }
namespace slippi::jukebox { void set_output_rate(uint32_t){} void mix(float*,size_t,double,double,uint32_t){} void mix(int16_t*,size_t,double,double,uint32_t){} bool sounding(){return false;} }
namespace match_sounds { void mix(float*,size_t,double,double,uint32_t){} void mix(int16_t*,size_t,double,double,uint32_t){} bool active(){return false;} }
using namespace host;
static int bad=0; static void ok(bool b,const char*w){ printf("%s %s\n", b?"ok    ":"FAILED", w); bad+=!b; }
static int polls;
static void run(int ms){ static uint8_t z[640]; const auto end=GetTickCount64()+ms; while(GetTickCount64()<end){ audio_push_native(z,640); audio_poll()&&++polls; Sleep(5);} }
static bool plays(){ const uint64_t a=g_ring_read.load(); run(150); return g_ring_read.load()>a; }
int main(){
  setvbuf(stdout,0,_IONBF,0);
  auto l=audio_list_devices(); for(auto&d:l) printf("   device %s\n", d.name.c_str());
  audio_set_remember(false); audio_set_buffering(1,40); audio_set_device(""); audio_open(0);
  const std::string def=g_open_device_id; std::string other; for(auto&d:l) if(d.id!=def) other=d.id;
  ok(plays(),"plays on the default");
  polls=0; for(auto&d:l) { audio_want(1,40,d.id.c_str()); run(60);} audio_want(1,40,other.c_str()); run(700);
  ok(polls==1 && g_open_device_id==other && plays(),"passed over the row: one switch, on the last device");
  polls=0; for(int i=0;i<60;++i){audio_want(1,40,other.c_str()); run(5);} ok(polls==0,"asked again each frame: nothing");
  audio_want(1,60,other.c_str()); run(400); ok(polls==0 && audio_target_ms()==60,"the size alone: as it plays");
  audio_want(1,60,"{0.0.0.00000000}.{00000000-0000-0000-0000-000000000001}"); run(700); ok(polls==1 && g_open_device_id==def && plays(),"an unplugged device: the default");
  polls=0; audio_want(1,60,""); run(700); ok(g_open_device_id==def && plays(),"Windows default");
  polls=0; g_open_device_id=other; { DeviceWatch w; w.OnDefaultDeviceChanged(eRender,eConsole,L"x"); } run(700);
  ok(polls==1 && g_open_device_id==def && plays(),"Windows' default moved: followed");
  polls=0; { DeviceWatch w; w.OnDeviceStateChanged(L"x",1); } run(700); ok(polls==0,"another device plugged in: left alone");
  polls=0; lose_device(); run(700); ok(polls==1 && !g_device_lost && plays(),"the stream died: opened again");
  polls=0; audio_want(0,60,""); run(700); ok(polls==1 && plays(),"Auto");
  audio_close(); audio_want(1,40,other.c_str()); run(500); ok(!audio_running(),"closed: stays closed");
  printf("%d failed\n",bad); return bad;
}
