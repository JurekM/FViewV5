#include "PrintLayout.h"

#include <algorithm>

namespace fview
{

namespace
{
/// The finest mark worth asking for. Chosen as one dot on 600 dpi hardware — see
/// hairlineWidthPixels()'s comment for why that, and not one device pixel.
constexpr int HAIRLINE_DPI{600};

/// @brief 1/600 in on one axis, floored at the one dot the device can actually place.
[[nodiscard]] int hairlineForAxis(int dpi)
{
  if (dpi <= 0)
  {
    return 1;
  }
  // Rounded, not truncated: at 900 dpi the ideal is 1.5 px and 2 is the nearer whole dot.
  const int px{(dpi + HAIRLINE_DPI / 2) / HAIRLINE_DPI};
  return std::max(1, px);
}
}  // namespace

int hairlineWidthPixels(int dpiX, int dpiY)
{
  return std::max(hairlineForAxis(dpiX), hairlineForAxis(dpiY));
}

PageLayout computePageLayout(const PageMetrics& metrics,
                             const SheetLayout& page,
                             size_t titleCount)
{
  PageLayout layout{};

  // Header and footer are both drawn in the header font, as on Windows.
  layout.headerHeightPx =
    page.header.show ? metrics.headerLineHeightPx + metrics.spacingPx : 0;
  layout.footerHeightPx =
    page.footer.show ? metrics.headerLineHeightPx + metrics.spacingPx : 0;
  layout.titleHeightPx =
    page.showTitles && 0 < titleCount
      ? static_cast<int>(titleCount) * metrics.bodyLineHeightPx
      : 0;

  layout.headerSeparatorY =
    0 < layout.headerHeightPx ? layout.headerHeightPx - metrics.spacingPx / 2 : 0;

  layout.bodyTopPx    = layout.headerHeightPx + layout.titleHeightPx;
  layout.bodyBottomPx = metrics.printHeightPx - layout.footerHeightPx;

  layout.footerSeparatorY =
    0 < layout.footerHeightPx ? layout.bodyBottomPx + metrics.spacingPx / 2 : 0;
  layout.footerY =
    0 < layout.footerHeightPx ? layout.bodyBottomPx + metrics.spacingPx : 0;

  layout.bodyHeightPx = metrics.printHeightPx - layout.headerHeightPx
                        - layout.footerHeightPx - layout.titleHeightPx;

  layout.linesPerPage =
    0 < metrics.bodyLineHeightPx ? layout.bodyHeightPx / metrics.bodyLineHeightPx : 0;
  layout.charsPerLine =
    0 < metrics.charWidthPx ? metrics.printWidthPx / metrics.charWidthPx : 0;

  return layout;
}

}  // namespace fview
