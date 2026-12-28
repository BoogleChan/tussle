// See label_text.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "label_text.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace launcher {

bool label_picture(const std::string& text, std::vector<uint8_t>& i8, int& width) {
  i8.assign((size_t)kLabelW * kLabelH, 0);
  width = 0;
  if (text.empty()) return true;
  std::vector<wchar_t> w(text.size() + 1);
  const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), w.data(), (int)w.size());
  if (n <= 0) return false;
  HDC dc = CreateCompatibleDC(nullptr);
  if (!dc) return false;
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof bi.bmiHeader;
  bi.bmiHeader.biWidth = kLabelW;
  bi.bmiHeader.biHeight = -kLabelH;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  bool ok = false;
  if (bmp && bits) {
    HGDIOBJ old_bmp = SelectObject(dc, bmp);
    LOGFONTW lf{};
    lf.lfHeight = -42;
    lf.lfWeight = FW_BLACK;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = ANTIALIASED_QUALITY;
    lstrcpynW(lf.lfFaceName, L"Arial Black", LF_FACESIZE);
    HFONT font = CreateFontIndirectW(&lf);
    HGDIOBJ old_font = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, w.data(), n, &size);
    if (size.cx > kLabelW - 6) {   // a long line: the same letters, narrower
      TEXTMETRICW tm{};
      GetTextMetricsW(dc, &tm);
      lf.lfWidth = tm.tmAveCharWidth * (kLabelW - 6) / size.cx;
      if (lf.lfWidth < 1) lf.lfWidth = 1;
      HFONT narrow = CreateFontIndirectW(&lf);
      SelectObject(dc, narrow);
      DeleteObject(font);
      font = narrow;
      GetTextExtentPoint32W(dc, w.data(), n, &size);
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    SetTextAlign(dc, TA_LEFT | TA_BASELINE);
    TextOutW(dc, 3, 47, w.data(), n);
    GdiFlush();
    const uint8_t* px = (const uint8_t*)bits;
    size_t at = 0;
    for (int ty = 0; ty < kLabelH; ty += 4)
      for (int tx = 0; tx < kLabelW; tx += 8)
        for (int y = 0; y < 4; ++y)
          for (int x = 0; x < 8; ++x) i8[at++] = px[((ty + y) * kLabelW + tx + x) * 4 + 1];
    width = (int)size.cx + 6 < kLabelW ? (int)size.cx + 6 : kLabelW;
    SelectObject(dc, old_font);
    SelectObject(dc, old_bmp);
    DeleteObject(font);
    ok = true;
  }
  if (bmp) DeleteObject(bmp);
  DeleteDC(dc);
  return ok;
}

}  // namespace launcher
#else
namespace launcher {
bool label_picture(const std::string&, std::vector<uint8_t>&, int&) { return false; }
}  // namespace launcher
#endif
