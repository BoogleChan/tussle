// Screenshots for test runs: --screenshot <folder> saves the game's own picture (the display copy's
// rectangle of the EFB, at the internal resolution, before the window's scaling and bars) as PNG files,
// so an agent or a test can see a screen without anyone looking at the window. Works on Vulkan,
// Direct3D 12 and Direct3D 11, with the window hidden (--hidden) or shown, on either engine.
//
//   melee_port --engine native --hidden --script boot_to_css.txt --frames 900 --screenshot shots
//              [--screenshot-every 60] [--screenshot-at 300,600,899]
//
// Files are shots/frame_000300.png, numbered by presented picture (the first is 1). With neither
// --screenshot-every nor --screenshot-at, every 60th picture is saved. It uses the renderers' frame tap
// (gx::PresentPacer::wants_pixels, the Groovy MiSTer stream's path), so it is off in CRT mode and on
// the MiSTer (which own that tap), and costs nothing on the pictures it does not save.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace app {
struct ScreenshotOptions {
  std::string folder;              // empty: off
  uint32_t every = 0;              // save every Nth picture (0 with no list: 60)
  std::vector<uint32_t> at;        // and these pictures
};
// Starts saving, if options.folder is set and no other pacer owns the frame tap. Call after the
// renderer is made and CRT pacing has started.
void screenshot_start(const ScreenshotOptions& options);
void screenshot_stop();
// Writes 8-bit RGB as a PNG (stored, not compressed: no library needed). True on success.
bool write_png_rgb(const std::string& path, const uint8_t* rgb, int width, int height);
}  // namespace app
