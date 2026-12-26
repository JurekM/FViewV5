// DisplayStyle.cpp
// Visual presentation settings implementation

#include "DisplayStyle.h"
#include "FontResolve.h"
#include "Helpers.h"
#include "Settings.h"
#include <PlatformFont.h>   // common — the platform font-family chain
#include <StyleColor.h>     // common — colour maths
#include <StyleComposer.h>  // common — composition and the derived areas
#include "Utilities.h"
#include <algorithm>
#include <vector>
#include <sstream>
#include <iomanip>
#include <wil/result.h>
#include <spdlog/spdlog.h>

namespace
{
/// Index into the four text formats. Keep in step with getTextFormat().
[[nodiscard]] size_t formatIndex(bool bold, bool italic)
{
  return (bold ? 2U : 0U) | (italic ? 1U : 0U);
}
}  // namespace

// Create device-dependent resources
void DisplayStyle::createResources(ID2D1RenderTarget& renderTarget, IDWriteFactory& writeFactory)
{
  resolveFontName();

  // DirectWrite CreateTextFormat expects fontSize in DIPs (1/96 inch).
  // Settings store size in typographic points (1/72 inch).
  constexpr float POINTS_TO_DIPS{96.0F / 72.0F};

  // Four formats rather than two: compose() can put bold or italic on any run, so
  // the old "normal plus a hand-named bookmark format" no longer spans the cases.
  for (const bool bold : {false, true})
  {
    for (const bool italic : {false, true})
    {
      wil::com_ptr<IDWriteTextFormat>& format{_textFormats[formatIndex(bold, italic)]};
      const HRESULT hr{writeFactory.CreateTextFormat(
        _fontName.c_str(),
        nullptr,
        bold ? DWRITE_FONT_WEIGHT_BOLD : mapFontWeight(_surface.font.weight),
        // Emphasis is added ON the surface font, never a replacement for it: a run that
        // is not italic keeps the surface's slant, as one that is not bold keeps its
        // weight on the line above. Forcing NORMAL here drew an italic font upright.
        (italic || _surface.font.italic) ? DWRITE_FONT_STYLE_ITALIC
                                         : DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        _fontSize * POINTS_TO_DIPS,
        L"en-us",
        format.put())};

      if (SUCCEEDED(hr))
      {
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        // Each line is displayed on one screen line
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
      }
    }
  }

  calculateMetrics(writeFactory);

  // Every state combination is pre-created. Only about 48 of the 256 are reachable
  // -- error/incomplete/title are mutually exclusive line classes and the two match
  // states are exclusive per run -- but working out which is more code than filling
  // them all, a solid-colour brush involves no GPU upload, and an unreachable slot
  // costs one brush. The payoff is a branch-free paint path with no null checks.
  for (size_t index{0}; index < _composed.size(); ++index)
  {
    const fview::style::StateSet states{index};
    const fview::style::ResolvedStyle resolved{fview::style::compose(_surface, states)};
    renderTarget.CreateSolidColorBrush(toColor(resolved.foreground),
                                       _composed[index].foreground.put());
    renderTarget.CreateSolidColorBrush(toColor(resolved.background),
                                       _composed[index].background.put());
  }

  // Derived and system areas.
  const fview::style::ElementStyle& text{
    styleFor(_surface, fview::style::ElementId::Text)};

  const fview::style::ElementStyle gutter{fview::style::deriveGutterStyle(text)};
  OwnedPair& gutterPair{_areas[static_cast<size_t>(Area::Gutter)]};
  renderTarget.CreateSolidColorBrush(toColor(fview::style::toRgb(gutter.foreground)),
                                     gutterPair.foreground.put());
  renderTarget.CreateSolidColorBrush(toColor(fview::style::toRgb(gutter.background)),
                                     gutterPair.background.put());

  // The dead zone's foreground is populated because deriveDeadZoneStyle() returns the
  // text foreground, but nothing draws text there -- do not go looking for the call site.
  const fview::style::ElementStyle dead{fview::style::deriveDeadZoneStyle(text)};
  OwnedPair& deadPair{_areas[static_cast<size_t>(Area::DeadZone)]};
  renderTarget.CreateSolidColorBrush(toColor(fview::style::toRgb(dead.foreground)),
                                     deadPair.foreground.put());
  renderTarget.CreateSolidColorBrush(toColor(fview::style::toRgb(dead.background)),
                                     deadPair.background.put());
}

// Discard device-dependent resources
void DisplayStyle::discardResources()
{
  for (auto& format : _textFormats)
  {
    format.reset();
  }
  for (auto& pair : _composed)
  {
    pair.foreground.reset();
    pair.background.reset();
  }
  for (auto& pair : _areas)
  {
    pair.foreground.reset();
    pair.background.reset();
  }
}

// If we have all resources, no need to re-create
bool DisplayStyle::isValid() const
{
  // The tables are filled as a unit, so the first slot of each stands for all of it.
  return _textFormats[0] &&
    _composed[0].foreground &&
    _composed[0].background &&
    _areas[0].foreground;
}

DisplayStyle::BrushPair DisplayStyle::brushesFor(fview::style::StateSet states) const
{
  const OwnedPair& pair{_composed[states.to_ulong()]};
  return BrushPair{.foreground = pair.foreground.get(), .background = pair.background.get()};
}

DisplayStyle::BrushPair DisplayStyle::brushesFor(Area area) const
{
  const OwnedPair& pair{_areas[static_cast<size_t>(area)]};
  return BrushPair{.foreground = pair.foreground.get(), .background = pair.background.get()};
}

IDWriteTextFormat* DisplayStyle::getTextFormat(bool bold, bool italic) const
{
  const wil::com_ptr<IDWriteTextFormat>& format{_textFormats[formatIndex(bold, italic)]};
  // A styled variant can fail to create where the plain one succeeded (a family with
  // no italic face, say); falling back keeps the run drawn rather than dropped.
  return format ? format.get() : _textFormats[0].get();
}

// Increase font size by 10%
bool DisplayStyle::increaseFontSize()
{
  const float oldSize{_fontSize};
  _fontSize = (std::min)(_fontSize * FONT_SCALE_FACTOR, MAX_FONT_SIZE);
  return _fontSize != oldSize;
}

// Decrease font size by 10%
bool DisplayStyle::decreaseFontSize()
{
  const float oldSize{_fontSize};
  _fontSize = (std::max)(_fontSize / FONT_SCALE_FACTOR, MIN_FONT_SIZE);
  return _fontSize != oldSize;
}

// Reset font size to configured default
bool DisplayStyle::resetFontSize()
{
  const float oldSize{_fontSize};
  _fontSize = _configuredFontSize;
  return _fontSize != oldSize;
}

void DisplayStyle::setLineSpacing(float spacing)
{
  _lineSpacing = spacing;
  discardResources();
}

// Calculate text metrics
void DisplayStyle::calculateMetrics(IDWriteFactory& writeFactory)
{
  if (!_textFormats[0])
  {
    return;
  }

  // Create a temporary layout to measure text
  const wchar_t* sampleText{L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"};
  wil::com_ptr<IDWriteTextLayout> layout;

  const HRESULT hr{writeFactory.CreateTextLayout(
    sampleText,
    static_cast<UINT32>(wcslen(sampleText)),
    _textFormats[0].get(),
    1000.0F,
    100.0F,
    layout.put()
  )};

  if (SUCCEEDED(hr))
  {
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);

    _lineHeight = metrics.height * _lineSpacing;
    _charWidth = metrics.width / static_cast<float>(wcslen(sampleText));  // Average char width
  }
  else
  {
    // Fallback values
    _lineHeight = 16.0F;
    _charWidth = 8.0F;
  }
}

// Resolve the configured family against the platform chain
void DisplayStyle::resolveFontName()
{
  // The chain resolution is shared with the Settings dialogs, so the family a tab shows is
  // the family this renderer uses -- see guiwin32/FontResolve.h for why that is one
  // function. The one difference is a configured family this machine lacks: the tab keeps
  // showing it, and this draws with the chain instead of DirectWrite's proportional
  // substitute. The log line below says which happened.
  const std::string resolved{drawnFontFamily(_surface.font.family)};
  if (!resolved.empty())
  {
    _fontName = fview::m2w(resolved);
  }
  else
  {
    SPDLOG_WARN("No family in the platform chain is installed; keeping '{}'",
                fview::w2m(_fontName));
  }

  // The family actually drawn with, and the configured size, once per change: an empty
  // configured family means "whatever this machine has", which differs between machines
  // and explains a complaint. createResources() runs on every zoom step and device loss,
  // and the Settings preview has a style of its own, hence one process-wide memory of
  // what was last logged; zoom changes neither the family nor the configured size. Not
  // before applySettings(): the window draws once with the built-in defaults while it is
  // created, and logging that resolution put a font in the log nobody had configured.
  static std::wstring loggedFont{};
  if (const std::wstring font{_fontName + L" " + std::to_wstring(_configuredFontSize)};
      _settingsApplied && font != loggedFont)
  {
    loggedFont = font;
    SPDLOG_INFO("Font resolved: '{}' (configured '{}'), {:.1f}pt", fview::w2m(_fontName),
                _surface.font.family.empty() ? "automatic" : _surface.font.family,
                _configuredFontSize);
  }
}

// Apply appearance settings
void DisplayStyle::applySettings(const fview::style::Appearance& appearance)
{
  _surface = appearance.display.body;
  _fontSize = _surface.font.size;
  _configuredFontSize = _surface.font.size;
  _settingsApplied = true;

  // The family is resolved against the system font collection in createResources(),
  // which is where the DWrite factory is in hand.
  discardResources();

  SPDLOG_DEBUG("Applied appearance settings: family='{}' size={:.1f}",
              _surface.font.family.empty() ? "<platform chain>" : _surface.font.family.c_str(),
              _fontSize);
}

D2D1_COLOR_F DisplayStyle::toColor(fview::RgbColor color)
{
  return D2D1::ColorF(static_cast<float>(color.red) / 255.0F,
                      static_cast<float>(color.green) / 255.0F,
                      static_cast<float>(color.blue) / 255.0F);
}

// Parse hex color string to D2D1_COLOR_F
D2D1_COLOR_F DisplayStyle::hexToColor(const std::string& hexColor)
{
  // Invalid input renders red so a malformed color in the settings file is visible
  const auto rgb{fview::parseHexColor(hexColor).value_or(fview::RgbColor{.red = 255, .green = 0,
                                                                         .blue = 0})};
  return D2D1::ColorF(static_cast<float>(rgb.red) / 255.0F,
                      static_cast<float>(rgb.green) / 255.0F,
                      static_cast<float>(rgb.blue) / 255.0F);
}

// Convert D2D1_COLOR_F to hex string
std::string DisplayStyle::colorToHex(const D2D1_COLOR_F& color)
{
  auto set{[](char* pos, float color)
    {
      const char hex[17]{"0123456789ABCDEF"};
      auto bin{static_cast<unsigned char>(color * 255.0F)};
      pos[0] = hex[static_cast<unsigned>(bin) >> 4U];
      pos[1] = hex[static_cast<unsigned>(bin) & 0x0FU];
    }};

  std::string hexColor{};
  hexColor.resize(7, 0);
  hexColor[0] = '#';
  set(&hexColor[1], color.r);
  set(&hexColor[3], color.g);
  set(&hexColor[5], color.b);

  return hexColor;
}

// Map CSS/OpenType weight to DWRITE_FONT_WEIGHT
DWRITE_FONT_WEIGHT DisplayStyle::mapFontWeight(int weight)
{
  // CSS/OpenType uses 100-1000 scale
  // DirectWrite uses DWRITE_FONT_WEIGHT enum with same values
  // Clamp to valid range
  weight = (std::max)(100, (std::min)(1000, weight));
  return static_cast<DWRITE_FONT_WEIGHT>(weight);
}

// Map DWRITE_FONT_WEIGHT to CSS/OpenType weight
int DisplayStyle::unmapFontWeight(DWRITE_FONT_WEIGHT weight)
{
  return static_cast<int>(weight);
}
