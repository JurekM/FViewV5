#include "PrintStyle.h"

namespace
{

/// Invalid input prints red so a malformed colour in the settings file is visible.
fview::RgbColor colourOf(const std::string& hex)
{
  return fview::parseHexColor(hex).value_or(fview::RgbColor{.red = 255, .green = 0, .blue = 0});
}

}  // namespace

namespace fview
{

PrintRunStyle elementStyle(const style::Surface& surface, style::ElementId element)
{
  const style::ElementStyle& style{styleFor(surface, element)};
  // TEXT is the base every other element sits on, which is what compose() does for the
  // screen (StyleComposer.cpp seeds bold and italic from Text, then ORs the active layers).
  // Adding it here makes the printed page and the settings dialog's colour patches agree
  // about emphasis: the patches render compose()'s output, so before this a bold Body text
  // element showed bold in the grid and printed bold only on body lines.
  //
  // This is NOT the deferred "adopt compose() wholesale" step — that brings layer blending
  // and enforceContrast() against paper white, which changes how pages LOOK and needs its
  // own test print. Only the bold/italic base moves here; colours are untouched.
  const style::ElementStyle& text{styleFor(surface, style::ElementId::Text)};
  return {.colour = colourOf(style.foreground),
          .bold = style.bold || text.bold || 700 <= surface.font.weight,
          .italic = style.italic || text.italic || surface.font.italic};
}

PrintRunStyle pickPrintStyle(const LineInformation& info,
                             bool isBookmarked,
                             const style::Surface& body)
{
  if (info.isErrorMessage)
  {
    return elementStyle(body, style::ElementId::Error);
  }
  if (info.isIncomplete)
  {
    return elementStyle(body, style::ElementId::Incomplete);
  }
  if (isBookmarked)
  {
    return elementStyle(body, style::ElementId::Bookmark);
  }
  return elementStyle(body, style::ElementId::Text);
}

PrintRunStyle titleStyle(const style::Surface& body)
{
  return elementStyle(body, style::ElementId::Title);
}

PrintRunStyle headerStyle(const style::Surface& furniture)
{
  // The furniture surface has one element that means anything -- the band is all one run --
  // so Text is where its colour, weight and slant come from.
  return elementStyle(furniture, style::ElementId::Text);
}

}  // namespace fview
