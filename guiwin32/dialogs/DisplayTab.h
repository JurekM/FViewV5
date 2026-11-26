// DisplayTab.h
#pragma once
#include <windows.h>
#include <array>
#include <functional>
#include <vector>
#include <string>
#include "Settings.h"
#include <StyleModel.h>  // common — ElementId, ELEMENT_COUNT
#include <d2d1.h>
#include <dwrite.h>
#include <wil/com.h>
#include <memory>
#include "rendering/DisplayStyle.h"
#include "rendering/LineCache.h"
#include "rendering/SelectionState.h"
#include "rendering/VirtualScrollView.h"
#include <StdBookmarkStore.h>  // common — an empty store for the preview
#include <ColorSchemes.h>      // common — the scheme picker's entries

/// @brief Display settings tab — font, per-element styles, live preview
class DisplayTab
{
public:
  DisplayTab() = default;
  ~DisplayTab() = default;
  DisplayTab(const DisplayTab&) = delete;
  DisplayTab& operator=(const DisplayTab&) = delete;

  /// @param schemes The picker's entries, built-ins first (fview::availableSchemes()).
  void create(HWND hParent, const fview::Settings& settings,
              std::vector<fview::SchemeChoice> schemes);
  void applySettings(fview::Settings& settings) const;

  /// @brief What Load does with the chosen entry. The tab asks rather than acts: a scheme
  ///        also holds the print colours, which are the Print tab's.
  void setLoadSchemeCallback(std::function<void(const fview::SchemeChoice&)> callback)
  {
    _loadScheme = std::move(callback);
  }

  /// @brief Take a loaded scheme's display colours, keeping this tab's font and spacing.
  void adoptColors(const fview::style::Surface& colors);
  [[nodiscard]] HWND getHwnd() const { return _hwnd; }

private:
  static INT_PTR CALLBACK dlgProc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp);
  INT_PTR handleMessage(UINT msg, WPARAM wp, LPARAM lp);

  void initControls(const fview::Settings& settings);
  void updateFontPill();
  void updatePreview();
  /// The Bold and Italic boxes are a view of the element styles: set them from _surface.
  void refreshEmphasisBoxes();
  void onLoadScheme();

  void onChooseFont();
  void onChooseColor(int swatchCtrlId);

  void drawSwatch(DRAWITEMSTRUCT* dis);
  void drawPreview(DRAWITEMSTRUCT* dis);

  /// @brief Build the Direct2D machinery the preview draws through, once.
  /// @returns false if D2D is unavailable, in which case the preview stays blank rather
  ///          than falling back to a hand-drawn imitation — a fallback that looked almost
  ///          right would be worse than an empty panel, because it would be believed.
  bool ensurePreviewResources(HDC hdc);

  // Map swatch control ID → color string reference in working data
  std::string& colorForSwatch(int ctrlId);
  /// @brief Repaint both patches of one row — they are two views of one composed result.
  /// @brief Repaint every element patch, not just one row.
  /// @details They show `compose()`'s output and every composition starts from Text, so a
  ///          change to Text moves the blended elements and re-runs enforceContrast() for
  ///          all of them.
  void repaintElementGrid();

  HWND _hwnd{nullptr};

  // Working data (kept in sync with controls)
  std::string  _fontFamily{"Consolas"};
  float        _fontSize{10.0f};
  float        _lineSpacing{1.2f};
  bool         _showHScrollBar{true};
  bool         _showTitles{false};
  bool         _showGutter{false};

  std::vector<fview::SchemeChoice> _schemes{};
  std::function<void(const fview::SchemeChoice&)> _loadScheme{};

  /// The surface being edited — the model's own type, not four parallel arrays beside it.
  /// @details Edits are written straight in here and the row repainted, so the patches
  ///          cannot drift from what gets saved, and so `compose()` has something to
  ///          compose. Painting from the raw fields instead is what made the Current line
  ///          row read black-on-black and let an equal foreground/background pair render
  ///          as one flat block: both are things `compose()` resolves and no copy of the
  ///          data outside it can. `styleFor(_surface, element)` is the accessor; the row
  ///          index is only ever a control-ID offset.
  fview::style::Surface _surface{};

  // --- The preview's renderer ------------------------------------------------------
  // Not a second painter: a VirtualScrollView, the same class the file view uses, drawing
  // the shared sample document from common/StyleSample.h. The panel is an owner-drawn
  // static, so the target is an ID2D1DCRenderTarget bound to its HDC rather than the
  // live view's ID2D1HwndRenderTarget — which is why render() takes the base interface.
  //
  // Its own DisplayStyle, because Direct2D resources belong to the device that made them:
  // brushes created against the window's target cannot be drawn with here. It is rebuilt
  // from _surface on every repaint, which is what makes the preview track an edit.
  wil::com_ptr<ID2D1Factory>        _d2dFactory{};
  wil::com_ptr<IDWriteFactory>      _writeFactory{};
  wil::com_ptr<ID2D1DCRenderTarget> _previewTarget{};
  std::unique_ptr<DisplayStyle>     _previewStyle{};
  std::unique_ptr<LineCache>        _previewCache{};
  std::unique_ptr<VirtualScrollView> _previewView{};
  fview::StdBookmarkStore           _previewBookmarks{};
  SelectionState                    _previewSelection{};
};
