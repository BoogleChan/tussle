// Cosmetics, module webp_file: see webp_file.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "webp_file.h"

#include <cstring>

#include "libwebp/src/webp/decode.h"   // (third_party is on the include path)

namespace cosmetics {

bool read_webp(const uint8_t* data, size_t size, PngPicture& out) {
  out = PngPicture();
  WebPBitstreamFeatures f;
  if (!data || size < 16 || WebPGetFeatures(data, size, &f) != VP8_STATUS_OK) return false;
  if (f.has_animation || f.width < 1 || f.height < 1 || f.width > kPngSideMost || f.height > kPngSideMost) return false;
  out.rgba.resize((size_t)f.width * (size_t)f.height * 4);
  if (!WebPDecodeRGBAInto(data, size, out.rgba.data(), out.rgba.size(), f.width * 4)) { out = PngPicture(); return false; }
  out.width = f.width;
  out.height = f.height;
  return true;
}

bool read_picture(const uint8_t* data, size_t size, PngPicture& out) {
  if (data && size >= 12 && !std::memcmp(data, "RIFF", 4) && !std::memcmp(data + 8, "WEBP", 4)) return read_webp(data, size, out);
  return read_png(data, size, out);
}

}  // namespace cosmetics
