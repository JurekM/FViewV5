#include "DisplayStyleQt.h"
#include "FontResolve.h"

#include <algorithm>

#include <QFontDatabase>
#include <QFontInfo>
#include <QFontMetricsF>

#include <PlatformFont.h>
#include <StyleColor.h>
#include <StyleComposer.h>
#include <Utilities.h>
#include <spdlog/spdlog.h>

namespace
{
constexpr float MIN_FONT_SIZE{6.0F};
constexpr float MAX_FONT_SIZE{72.0F};
constexpr float FONT_SCALE_FACTOR{1.1F};

/// The first family the system actually has, preferring the configured one.
/// A FontSpec ships an empty family by design, meaning "resolve from the chain".
[[nodiscard]] QFont resolveFamily(const std::string& configured)
{
  // The name comes from the shared resolver, so the family this renderer paints with is
  // the family the Settings tabs display. The style hint stays: it only guides Qt's
  // substitution if the named family disappears between here and the paint.
  QFont font{QString::fromStdString(resolveFontFamily(configured))};
  font.setStyleHint(QFont::Monospace);
  return font;
}
}  // namespace

DisplayStyleQt::DisplayStyleQt()
{
  _font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  _surface = fview::style::createDefaultAppearance().display.body;
  cacheDerivedColors();
  computeMetrics();
}

void DisplayStyleQt::applySettings(const fview::style::Appearance& appearance, float lineSpacing)
{
  _lineSpacing = lineSpacing;
  _surface = appearance.display.body;

  applyFont(_surface.font);
  cacheDerivedColors();
  computeMetrics();
}

void DisplayStyleQt::applyFont(const fview::style::FontSpec& spec)
{
  QFont candidate{resolveFamily(spec.family)};
  candidate.setPointSizeF(spec.size);  // points directly; no DIP conversion in Qt
  _configuredPointSize = spec.size;
  // Qt6 QFont::Weight already uses the 100–900 OpenType scale — no mapping
  candidate.setWeight(static_cast<QFont::Weight>(spec.weight));
  candidate.setItalic(spec.italic);
  _font = candidate;

  // The family actually drawn with — QFontInfo reports Qt's real match, not the request —
  // once per change: an empty configured family means "whatever this machine has", which
  // differs between machines. The Settings preview has a style of its own, hence one
  // process-wide memory of what was last logged.
  static QString loggedFont{};
  const QString family{QFontInfo{_font}.family()};
  if (const QString font{family + QLatin1Char(' ') + QString::number(spec.size)}; font != loggedFont)
  {
    loggedFont = font;
    SPDLOG_INFO("Font resolved: '{}' (configured '{}'), {:.1f}pt", family.toStdString(),
                spec.family.empty() ? "automatic" : spec.family, spec.size);
  }
}

bool DisplayStyleQt::increaseFontSize()
{
  const float oldSize{static_cast<float>(_font.pointSizeF())};
  const float newSize{std::min(oldSize * FONT_SCALE_FACTOR, MAX_FONT_SIZE)};
  if (newSize == oldSize)
  {
    return false;
  }
  _font.setPointSizeF(newSize);
  computeMetrics();
  return true;
}

bool DisplayStyleQt::decreaseFontSize()
{
  const float oldSize{static_cast<float>(_font.pointSizeF())};
  const float newSize{std::max(oldSize / FONT_SCALE_FACTOR, MIN_FONT_SIZE)};
  if (newSize == oldSize)
  {
    return false;
  }
  _font.setPointSizeF(newSize);
  computeMetrics();
  return true;
}

bool DisplayStyleQt::resetFontSize()
{
  if (static_cast<float>(_font.pointSizeF()) == _configuredPointSize)
  {
    return false;
  }
  _font.setPointSizeF(_configuredPointSize);
  computeMetrics();
  return true;
}

void DisplayStyleQt::cacheDerivedColors()
{
  // The current-line and bookmark blends that used to live here are what compose()
  // now does, and the NTSC luma weights they switched on are replaced by StyleColor's
  // WCAG ones. What is left is the two regions composition does not cover.
  const fview::style::ElementStyle& text{
    styleFor(_surface, fview::style::ElementId::Text)};
  const fview::style::ResolvedStyle base{
    fview::style::compose(_surface, fview::style::StateSet{})};
  _textColor = toColor(base.foreground);
  _backgroundColor = toColor(base.background);

  const fview::style::ElementStyle gutter{fview::style::deriveGutterStyle(text)};
  _gutterTextColor = toColor(fview::style::toRgb(gutter.foreground));
  _gutterBackgroundColor = toColor(fview::style::toRgb(gutter.background));

  const fview::style::ElementStyle dead{fview::style::deriveDeadZoneStyle(text)};
  _deadZoneColor = toColor(fview::style::toRgb(dead.background));
}

void DisplayStyleQt::computeMetrics()
{
  const QFontMetricsF metrics{_font};
  _lineHeight = static_cast<float>(metrics.height()) * _lineSpacing;
  _ascent = static_cast<float>(metrics.ascent());

  // Average character width over a representative sample (matches the Windows
  // DisplayStyle approach; for a fixed-pitch font every character is the same)
  const QString sample{QStringLiteral(
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789")};
  _charWidth = static_cast<float>(metrics.horizontalAdvance(sample)) /
               static_cast<float>(sample.length());
}
