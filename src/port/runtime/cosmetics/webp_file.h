// Cosmetics, module webp_file: a WebP picture into RGBA, for the thumbnails SSBM Nucleus shows for its stage skins and
// effects (nucleus.h). The decoding is libwebp's (third_party/libwebp, its decoder only); this caps the picture's size
// before anything is decoded. Still pictures; an animation gives nothing.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

#include "png_file.h"

namespace cosmetics {

bool read_webp(const uint8_t* data, size_t size, PngPicture& out);
// A picture of either kind, told by its first bytes.
bool read_picture(const uint8_t* data, size_t size, PngPicture& out);

}  // namespace cosmetics
