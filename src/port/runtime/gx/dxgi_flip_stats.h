// When each flip reached the screen (Direct3D 11 and 12): DXGI's frame statistics give the time of
// the refresh a present was shown at (SyncQPCTime). Against the time the present was made, that says
// how long a flip takes to reach the screen and, on a VRR screen, whether VRR is really on: with it,
// that time is short and steady (the flip starts the scan); without it, it spreads over a whole
// refresh (the flip waits for the next fixed one). Only kept when the pacer asks (VRR + frame delay).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi.h>

#include "gx_core.h"

namespace gx {

class FlipStats {
 public:
  void before_present() { QueryPerformanceCounter(&pending_); }
  // After a present: its number with its time, then any flip the screen has reported since.
  void after_present(IDXGISwapChain* sc, PresentPacer* pacer) {
    if (!sc || !pacer || !pacer->wants_flip_times()) return;
    UINT id = 0;
    if (SUCCEEDED(sc->GetLastPresentCount(&id))) {
      ids_[next_] = id;
      qpc_[next_] = pending_.QuadPart;
      next_ = (next_ + 1) % kKept;
    }
    DXGI_FRAME_STATISTICS st{};
    if (FAILED(sc->GetFrameStatistics(&st)) || st.PresentCount == last_reported_ || st.SyncQPCTime.QuadPart == 0) return;
    last_reported_ = st.PresentCount;
    for (int i = 0; i < kKept; ++i) {
      if (ids_[i] != st.PresentCount || !qpc_[i]) continue;
      LARGE_INTEGER f;
      QueryPerformanceFrequency(&f);
      pacer->flip_landed((double)(st.SyncQPCTime.QuadPart - qpc_[i]) / (double)f.QuadPart);
      break;
    }
  }

 private:
  static constexpr int kKept = 16;
  UINT ids_[kKept] = {};
  LONGLONG qpc_[kKept] = {};
  int next_ = 0;
  UINT last_reported_ = 0;
  LARGE_INTEGER pending_{};
};

}  // namespace gx
