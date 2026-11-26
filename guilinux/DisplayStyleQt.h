// DisplayStyleQt.h
// Fonts, colors and text metrics for the Qt render path, resolved from
// fview::style::Appearance. The Qt counterpart of guiwin32/rendering/DisplayStyle.
//
// Font sizes: Qt takes typographic points directly (QFont::setPointSizeF) —
// the DirectWrite points→DIPs conversion (×96/72) from the Windows GUI does
// NOT apply here.
//
// Line colors are NOT cached here. Everything a line's state implies comes from
// fview::style::composeRuns() at paint time, so this class holds only what
// composition cannot supply: the font, the metrics, and the two regions that are
// derived rather than composed (gutter and dead zone).

#pragma once

#include <QColor>
#include <QFont>

#include <Settings.h>
#include <StyleModel.h>

class DisplayStyleQt
{
public:
  DisplayStyleQt();

  /// Resolve fonts and colors from settings and recompute metrics.
  void applySettings(const fview::style::Appearance& appearance, float lineSpacing);

  /// Zoom: ×1.1 per step, clamped to [6, 72] points (same constants as the
  /// Windows DisplayStyle). Return true when the size actually changed.
  bool increaseFontSize();
  bool decreaseFontSize();
  bool resetFontSize();

  [[nodiscard]] const QFont& font() const
  {
    return _font;
  }

  /// The surface every line composes against.
  [[nodiscard]] const fview::style::Surface& surface() const
  {
    return _surface;
  }

  /// The unstyled base — the viewport clear and any text drawn outside a line.
  [[nodiscard]] QColor textColor() const
  {
    return _textColor;
  }

  [[nodiscard]] QColor backgroundColor() const
  {
    return _backgroundColor;
  }

  // Derived regions: window furniture rather than line states, so they come from
  // deriveGutterStyle() / deriveDeadZoneStyle() rather than from composition.
  [[nodiscard]] QColor gutterTextColor() const
  {
    return _gutterTextColor;
  }

  [[nodiscard]] QColor gutterBackgroundColor() const
  {
    return _gutterBackgroundColor;
  }

  [[nodiscard]] QColor deadZoneColor() const
  {
    return _deadZoneColor;
  }

  // Metrics (float variants so geometry agrees with the model's float hitTest math)
  [[nodiscard]] float lineHeight() const
  {
    return _lineHeight;
  }

  [[nodiscard]] float charWidth() const
  {
    return _charWidth;
  }

  [[nodiscard]] float ascent() const
  {
    return _ascent;
  }

  /// Model colour → QColor. Public so the paint loop can convert a composed run.
  [[nodiscard]] static QColor toColor(fview::RgbColor color)
  {
    return QColor{color.red, color.green, color.blue};
  }

private:
  void applyFont(const fview::style::FontSpec& spec);
  void cacheDerivedColors();
  void computeMetrics();

  fview::style::Surface _surface{};

  QFont _font{};
  float _lineSpacing{1.2F};
  float _configuredPointSize{10.0F};  // size from settings; resetFontSize target

  QColor _textColor{Qt::black};
  QColor _backgroundColor{Qt::white};
  QColor _gutterTextColor{Qt::darkGray};
  QColor _gutterBackgroundColor{Qt::lightGray};
  QColor _deadZoneColor{};

  float _lineHeight{16.0F};
  float _charWidth{8.0F};
  float _ascent{12.0F};
};
