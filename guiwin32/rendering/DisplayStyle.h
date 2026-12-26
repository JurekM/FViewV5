// DisplayStyle.h
// Visual presentation settings and resources for text display

#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wil/com.h>
#include <array>
#include <string>

#include <StyleModel.h>  // common — the style model (angle form skips this directory)

// Encapsulates all visual presentation resources and settings
// Owned by MainWindow, used by VirtualScrollView
// Handles device-dependent resource creation/recreation
class DisplayStyle
{
public:
  /// Non-owning view of a pre-created pair. Raw pointers, matching the getters it replaces.
  struct BrushPair
  {
    ID2D1SolidColorBrush* foreground{nullptr};
    ID2D1SolidColorBrush* background{nullptr};
  };

  // Create/recreate device-dependent resources
  // Called after render target creation or device lost
  void createResources(ID2D1RenderTarget& renderTarget, IDWriteFactory& writeFactory);

  // Discard device-dependent resources (on device lost)
  void discardResources();

  // Return 'true' if resources exist and do not need to be re-created
  bool isValid() const;

  /// @brief Brushes for text carrying these states.
  /// @details Indexed by StateSet::to_ulong(); every combination is pre-created, so
  ///          this never returns null while resources are valid and the paint path
  ///          needs no null checks.
  [[nodiscard]] BrushPair brushesFor(fview::style::StateSet states) const;

  /// Areas that are not composed: both derived from the text element. Selection was a
  /// third, from the system colours, until it became an element.
  enum class Area
  {
    Gutter,
    DeadZone,
    Count   // sentinel: sizes _areas so a new area cannot silently leave a slot unfilled
  };
  [[nodiscard]] BrushPair brushesFor(Area area) const;

  /// @brief The text format for a run's weight and slant.
  /// @details Four formats, one per bold/italic combination. compose() can put bold or
  ///          italic on any run -- the old pair of "normal plus a bookmark format"
  ///          only covered the one element anybody had hand-named.
  [[nodiscard]] IDWriteTextFormat* getTextFormat(bool bold = false, bool italic = false) const;

  // Get calculated metrics
  [[nodiscard]] float getLineHeight() const
  {
    return _lineHeight;
  }
  [[nodiscard]] float getCharWidth() const
  {
    return _charWidth;
  }
  /// @brief The current size in points, zoom included.
  [[nodiscard]] float getFontSize() const
  {
    return _fontSize;
  }

  /// @brief Increase font size by 10% (clamped to MAX_FONT_SIZE)
  /// @return true if size changed
  bool increaseFontSize();

  /// @brief Decrease font size by 10% (clamped to MIN_FONT_SIZE)
  /// @return true if size changed
  bool decreaseFontSize();

  /// @brief Reset font size to configured default
  /// @return true if size changed
  bool resetFontSize();

  /// @brief Apply appearance settings from fview::Settings
  /// @param appearance Appearance settings to apply
  /// @note Call createResources() after to apply changes to device
  void applySettings(const fview::style::Appearance& appearance);

  /// @brief Set line spacing multiplier (applied on next createResources())
  void setLineSpacing(float spacing);

  /// The surface every line composes against; the Display tab edits it in place.
  [[nodiscard]] const fview::style::Surface& getSurface() const
  {
    return _surface;
  }

  /// @note These are public so they can be tested

  /// @brief Convert hex color string "#RRGGBB" to D2D1_COLOR_F
  [[nodiscard]] static D2D1_COLOR_F hexToColor(const std::string& hexColor);

  /// @brief Convert D2D1_COLOR_F to hex string "#RRGGBB"
  [[nodiscard]] static std::string colorToHex(const D2D1_COLOR_F& color);

  /// @brief Convert a model colour to D2D1_COLOR_F
  [[nodiscard]] static D2D1_COLOR_F toColor(fview::RgbColor color);

  /// @brief Map CSS/OpenType weight (100-1000) to DWRITE_FONT_WEIGHT
  [[nodiscard]] static DWRITE_FONT_WEIGHT mapFontWeight(int weight);

  /// @brief Map DWRITE_FONT_WEIGHT to CSS/OpenType weight (100-1000)
  [[nodiscard]] static int unmapFontWeight(DWRITE_FONT_WEIGHT weight);

private:
  // Calculate text metrics (line height, char width)
  void calculateMetrics(IDWriteFactory& writeFactory);

  // Resolve _surface.font.family against the platform chain into _fontName, through the
  // same function the Settings dialogs use (guiwin32/FontResolve.h).
  void resolveFontName();

  struct OwnedPair
  {
    wil::com_ptr<ID2D1SolidColorBrush> foreground{};
    wil::com_ptr<ID2D1SolidColorBrush> background{};
  };

  // Device-dependent resources (recreated on device lost)
  // Four formats indexed by (bold << 1) | italic.
  std::array<wil::com_ptr<IDWriteTextFormat>, 4> _textFormats{};

  /// Indexed by StateSet::to_ulong().
  std::array<OwnedPair, 1U << fview::style::ELEMENT_COUNT> _composed{};
  std::array<OwnedPair, static_cast<size_t>(Area::Count)>  _areas;

  // Font size limits and scaling
  static constexpr float MIN_FONT_SIZE{6.0F};
  static constexpr float MAX_FONT_SIZE{72.0F};
  static constexpr float FONT_SCALE_FACTOR{1.1F};  // 10% per step

  // Style settings (device-independent - persist across device lost)
  fview::style::Surface _surface{fview::style::createDefaultAppearance().display.body};
  std::wstring _fontName{L"Consolas"};
  float _fontSize{10.0F};
  float _configuredFontSize{10.0F};  // Default size for reset
  bool _settingsApplied{false};      // the font is logged only once it is the configured one

  // Line spacing multiplier (device-independent)
  float _lineSpacing{1.2F};

  // Calculated metrics (device-independent)
  float _lineHeight{0.0F};
  float _charWidth{0.0F};
};
