// PrintTab.h
#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "Settings.h"

/// @brief Print settings tab — fonts, page setup, header/footer, colors, preview
class PrintTab
{
public:
  PrintTab() = default;
  ~PrintTab() = default;
  PrintTab(const PrintTab&) = delete;
  PrintTab& operator=(const PrintTab&) = delete;

  void create(HWND hParent, const fview::Settings& settings);
  /// @brief Copy the tab's state into @p settings. Not const: it refreshes the working
  ///        copy from the controls first (see collectFromControls).
  void applySettings(fview::Settings& settings);
  [[nodiscard]] HWND getHwnd() const { return _hwnd; }


  /// @brief What the Page Setup button does.
  /// @details The tab asks rather than acts: Page Setup belongs to MainWindow, which owns
  ///          the session DEVMODE and is the only place that knows what this driver
  ///          accepts. Linux draws the same line with a signal (PrintTab::pageSetupRequested).
  void setPageSetupCallback(std::function<void()> cb) { _pageSetupCallback = std::move(cb); }

  /// @brief Take the page attributes Page Setup just settled into this tab's working copy.
  /// @details Without this, OK would write the tab's pre-dialog values back over what the
  ///          user just chose -- applySettings() copies the whole of _ps.
  void adoptPageSettings(const fview::SheetLayout& page, const fview::PrinterSettings& printer);

  /// @brief Take a loaded colour scheme's page colours, keeping this tab's fonts.
  /// @details Load sits on the Display tab, and a scheme is display and print together, so
  ///          the dialog hands this tab its half. Without it OK would write the old print
  ///          colours back over the scheme just loaded.
  void adoptColors(const fview::style::Appearance::Page& colors);

private:
  static INT_PTR CALLBACK dlgProc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp);
  INT_PTR handleMessage(UINT msg, WPARAM wp, LPARAM lp);

  void initControls(const fview::Settings& settings);

  /// @brief Refresh `_ps` from the controls that hold their own value.
  /// @details Most of this tab writes straight into `_ps` when something changes — the
  ///          colour swatches, the bold/italic checkboxes, Page Setup. Five fields did not:
  ///          the header and footer text, their two visibility checkboxes, and line
  ///          spacing lived only in their controls until OK read them out. A `_ps`
  ///          live for some fields and stale for others is worse than uniformly stale,
  ///          because nothing looks wrong until someone reads it: the print test page would
  ///          print a header with no {CENTER}/{RIGHT} sections while the dialog showed them.
  ///          Called from the handlers for those controls, so `_ps` is always the current
  ///          truth, and again by anything that reads it.
  void collectFromControls();
  void updateHfFontPill();
  void updateBodyFontPill();
  void updatePageLayoutPill();
  void updateHeaderFooterEnabled();
  /// @brief Re-show the header/footer element row from headerFont.
  /// @details Its Bold and Italic are a view of the font's own weight and italic, not
  ///          overrides beside them, so anything that changes the font has to refresh them.
  void refreshHeaderFooterRow();
  void updatePreview();

  void onChooseHfFont();
  void onChooseBodyFont();
  void onPageSetup();
  void onPrintTestPage();
  void onChooseColor(int swatchCtrlId);
  void onPlaceholderMenu(int btnCtrlId);

  void drawSwatch(DRAWITEMSTRUCT* dis);
  void drawPreview(DRAWITEMSTRUCT* dis);

  std::string& colorForSwatch(int ctrlId);
  /// @brief The bold/italic overrides of the element a swatch edits, so its face text shows
  ///        the ink as it will print rather than merely its colour.
  [[nodiscard]] std::pair<bool, bool> emphasisForSwatch(int ctrlId) const;

  /// @brief The body element this swatch or checkbox edits, by control id.
  [[nodiscard]] fview::style::ElementStyle& bodyEl(fview::style::ElementId element);
  [[nodiscard]] const fview::style::ElementStyle& bodyEl(fview::style::ElementId element) const;

  /// @brief Re-show every element row from the styles behind it.
  void refreshElementRows();
  /// @brief Repaint all six colour patches — every one, whichever changed.
  void repaintSwatches();

  HWND _hwnd{nullptr};

  /// True while initControls() is filling the controls in.
  /// @details `SetDlgItemTextW` sends EN_CHANGE, and this tab's EN_CHANGE handlers call
  ///          collectFromControls(), which reads EVERY control. Setting the header text
  ///          therefore harvested a footer checkbox and edit that had not been filled in
  ///          yet, wrote the blanks into the working copy, and the next two lines displayed
  ///          them -- so a saved footer came back empty and unchecked every time while the
  ///          header, whose own controls were already set when its EN_CHANGE fired,
  ///          survived. Guarded here rather than in each handler for the same reason
  ///          collectFromControls() exists at all: a rule that lives in one place cannot be
  ///          forgotten by the next handler somebody adds.
  bool _loading{false};

  // Working copies. Three, because the reshape split one struct into the sheet's
  // arrangement, its ink, and the machine -- see common/Settings.h.
  fview::SheetLayout _page{};
  fview::style::Appearance::Page _ink{};
  fview::PrinterSettings _printer{};
  // Titles, so the test page shows the band at its real height. Read-only here: this tab
  // does not edit them (View > Save Selection as Titles does, once Windows has it).
  std::vector<fview::Title> _titles{};
  std::function<void()> _pageSetupCallback;
};
