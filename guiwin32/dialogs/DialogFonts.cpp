#include "DialogFonts.h"

#include "DpiScale.h"
#include "FontResolve.h"
#include "Helpers.h"

#include <string>

HFONT makeSwatchFont(HWND hwnd, bool bold, bool italic)
{
  constexpr float SWATCH_POINTS{9.0F};
  LOGFONTW lf{};
  lf.lfHeight  = DpiScale::of(hwnd).fontHeight(SWATCH_POINTS);
  lf.lfWeight  = bold ? FW_BOLD : FW_NORMAL;
  lf.lfItalic  = italic ? 1 : 0;
  lf.lfCharSet = DEFAULT_CHARSET;
  lf.lfQuality = CLEARTYPE_QUALITY;
  wcscpy_s(lf.lfFaceName, L"Segoe UI");
  return CreateFontIndirectW(&lf);
}

LOGFONTW toChooseFontLogFont(const fview::style::FontSpec& spec)
{
  LOGFONTW lf{};
  lf.lfHeight  = DpiScale::system().fontHeight(spec.size);
  lf.lfWeight  = spec.weight;
  lf.lfItalic  = spec.italic ? 1 : 0;
  lf.lfCharSet = DEFAULT_CHARSET;
  lf.lfQuality = DEFAULT_QUALITY;
  const std::wstring family{fview::m2w(resolveFontFamily(spec.family))};
  wcscpy_s(lf.lfFaceName, family.c_str());
  return lf;
}

float chosenPoints(const CHOOSEFONTW& cf)
{
  constexpr float TENTHS_PER_POINT{10.0F};
  return static_cast<float>(cf.iPointSize) / TENTHS_PER_POINT;
}
