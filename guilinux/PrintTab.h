// PrintTab.h — the Settings dialog's Print tab. Edits the page layout and page surfaces it is handed IN
// PLACE, so what the tab shows and what SettingsDialog saves cannot diverge; SettingsDialog
// owns the copy and MainWindow reads result() only on Accepted, so Cancel discards
// everything. There is no commit step: every control writes as it is edited, which is what
// lets the preview panel simply repaint and always agree with what will be saved.
//
// Layout is two columns: fonts and header/footer across the top, a full-width page-layout
// band beneath them, then the colour grid beside a preview area. The preview renders
// through PrintPreview — the same production print engine, not a hand-written painter — and
// is what replaced the per-row sample cells this tab used to carry.
#pragma once

#include <QWidget>

#include <cstddef>
#include <vector>

#include <Settings.h>    // common
#include <StyleModel.h>  // common — fview::style::Appearance::Page

class PrintPreview;
class QCheckBox;
class QDoubleSpinBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;

class PrintTab : public QWidget
{
  Q_OBJECT

public:
  /// @param working the print settings this tab edits in place
  PrintTab(fview::SheetLayout& page, fview::style::Appearance::Page& ink, QWidget* parent = nullptr);

  /// Repaint the page-layout summary after Page Setup has run.
  void refreshPageSummary();

  /// Repaint every colour row and the preview after a scheme was loaded into the ink this
  /// tab edits in place.
  void refreshColors();

signals:
  void pageSetupRequested();
  void testPageRequested();

private:
  void buildFonts(QGridLayout* root);
  void buildHeaderFooter(QGridLayout* root);
  void buildPageLayoutRow(QGridLayout* root);
  void buildColors(QGridLayout* root);
  void buildPreview(QGridLayout* root);
  /// Repaint the preview; every edit funnels here.
  void refreshPreview();

  void chooseFont(fview::style::FontSpec& spec, bool monospacedOnly, QLineEdit* summary);
  void chooseBodyFont();
  void refreshFontSummaries();
  void refreshRow(size_t row);
  /// @brief Repaint every row. Body text seeds elementStyle()'s emphasis for every other
  ///        body row (PrintStyle.cpp), so an edit to it has to reach every patch.
  void refreshAllRows();
  void pickRowColor(size_t row);
  [[nodiscard]] QPushButton* makePlaceholderButton(QLineEdit* target);

  fview::SheetLayout& _page;
  fview::style::Appearance::Page& _ink;

  QLabel* _pageSummary{nullptr};
  QLineEdit* _headerFontSummary{nullptr};
  QLineEdit* _bodyFontSummary{nullptr};

  QCheckBox* _showHeader{nullptr};
  QCheckBox* _showFooter{nullptr};
  QCheckBox* _showTitles{nullptr};
  QCheckBox* _showPrintAreaBox{nullptr};
  QLineEdit* _headerText{nullptr};
  QLineEdit* _footerText{nullptr};
  QDoubleSpinBox* _lineSpacing{nullptr};

  /// Renders the canned sample document through the production print engine.
  PrintPreview* _preview{nullptr};

  std::vector<QPushButton*> _rowColor{};
  std::vector<QCheckBox*> _rowBold{};
  std::vector<QCheckBox*> _rowItalic{};
};
