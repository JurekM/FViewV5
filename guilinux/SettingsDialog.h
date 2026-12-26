// SettingsDialog.h — modal settings editor. Works on a COPY of the
// settings; MainWindow reads result() after Accepted and owns the
// save-on-OK-only semantics, as on Windows.
#pragma once

#include <QDialog>

#include <array>
#include <vector>

#include <Settings.h>  // common
#include <StyleModel.h>  // fview::style::ELEMENT_COUNT
#include <ColorSchemes.h>  // fview::SchemeChoice

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;
class QVBoxLayout;
class QWidget;
class PrintTab;
class DisplayPreview;

class SettingsDialog : public QDialog
{
  Q_OBJECT

public:
  /// @param schemes The scheme picker's entries, built-ins first (fview::availableSchemes()).
  SettingsDialog(const fview::Settings& current, std::vector<fview::SchemeChoice> schemes,
                 QWidget* parent = nullptr);

  [[nodiscard]] fview::Settings result() const
  {
    return _working;
  }

  /// @brief Adopt the page attributes Page Setup just wrote.
  /// @details Page Setup is MainWindow's — it owns the printer and the session layout — but
  ///          this dialog holds a copy of Settings taken at construction, and MainWindow
  ///          assigns result() over _settings on OK. Without copying those four fields
  ///          across (margins — itself four sub-fields — plus pageSizeKey, orientation and
  ///          paperSource), that assignment would discard whatever Page Setup chose.
  void adoptPageSettings(const fview::SheetLayout& page, const fview::PrinterSettings& printer);

signals:
  void pageSetupRequested();
  void testPageRequested();
  /// A scheme would not load; the message is for the status line, where every outcome goes.
  void schemeNotLoaded(const QString& message);

private:
  void buildGeneralTab();
  void buildFormattingTab();
  enum class ColorField
  {
    Foreground,
    Background
  };

  void buildDisplayTab();
  void buildPrintTab();
  void buildElementGrid(QWidget* page, QVBoxLayout* pageLayout);
  /// @brief Load the picker's entry into every patch, the Print tab's included.
  void loadScheme();
  /// @brief Repaint one row's patches from the composed style of its sample states
  void refreshRow(fview::style::ElementId element);
  /// @brief Repaint every row. Text seeds compose() for all of them (StyleComposer.cpp),
  ///        so an edit to Text has to reach every patch, not just its own.
  void refreshAllRows();
  void syncElementRow(fview::style::ElementId element);
  void pickElementColor(fview::style::ElementId element, ColorField field);
  void loadOptions(const std::string& formatterName);
  void commitShownOptions();
  [[nodiscard]] bool validateOptions(QString& error) const;
  void accept() override;  // commits widget state into _working, then QDialog::accept()

  fview::Settings _working{};
  QTabWidget* _tabs{nullptr};
  QComboBox* _defaultFormatter{nullptr};
  QCheckBox* _autowrap{nullptr};
  QComboBox* _formatterSelect{nullptr};
  QTableWidget* _optionsTable{nullptr};
  std::string _shownFormatter{};
  QLineEdit* _fontSummary{nullptr};
  QCheckBox* _showTitles{nullptr};
  QCheckBox* _showGutter{nullptr};
  QDoubleSpinBox* _lineSpacing{nullptr};
  QCheckBox* _showHScrollBar{nullptr};
  DisplayPreview* _displayPreview{nullptr};
  PrintTab* _printTab{nullptr};

  // The two patch buttons per element, indexed by ElementId — the only per-row
  // state the dialog keeps. There is no parallel copy of the colours: edits go
  // straight into _working, and a row repaints by composing from it, so the
  // preview cannot drift from the value that will be saved.
  template <typename T>
  using PerElement = std::array<T, fview::style::ELEMENT_COUNT>;
  PerElement<QPushButton*> _fgPatch{};
  PerElement<QPushButton*> _bgPatch{};
  PerElement<QCheckBox*> _boldCheck{};
  PerElement<QCheckBox*> _italicCheck{};
  PerElement<QLabel*> _rowLabel{};

  std::vector<fview::SchemeChoice> _schemes{};
  QComboBox* _schemePicker{nullptr};
};
