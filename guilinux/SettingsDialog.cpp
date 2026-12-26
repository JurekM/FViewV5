#include "SettingsDialog.h"
#include "FontChooser.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontMetrics>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <array>

#include "ColorPatch.h"
#include "DisplayPreview.h"
#include "PrintTab.h"

#include <FormatterOptionsImpl.h>  // optionNames::removeRuntimeOptions
#include <Manager.h>              // Manager::createFormatter
#include <StyleColor.h>           // formatHexColor
#include <StyleComposer.h>        // compose

namespace
{

// "name:type" -> "type" ("bool" / "int" / "str"); empty when malformed
QString optionType(const std::string& key)
{
  const auto colon{key.rfind(':')};
  return colon == std::string::npos ? QString{}
                                    : QString::fromStdString(key.substr(colon + 1));
}

/// @brief Paint a patch as the element actually renders.
/// @details The face text is the raw stored value this patch edits, so the two
///          patches in a row stay distinguishable and the user can still see what
///          they chose — which matters because compose() runs enforceContrast()
///          and may render a foreground other than the one stored. The styling is
///          the composed result, so the patch shows the element, not the field.
///          An unreadable patch is unrepresentable: contrast is enforced inside
///          compose(), not here.
///
///          Hover, pressed and focus repeat the same fill deliberately. A patch is
///          a sample, not a button that should react: left to the platform style,
///          the one just clicked keeps a focus tint and stops matching its partner
///          in the same row, which reads as the two colours having diverged. Focus
///          still has to be visible for keyboard use, so it moves to the border,
///          drawn in the composed foreground — already contrast-checked against
///          this very background.
void showColorPatch(QPushButton* button, const std::string& ownValue,
                    const fview::style::ResolvedStyle& resolved)
{
  // Qualified: RgbColor lives in fview, formatHexColor in fview::style, so ADL
  // on the argument searches the wrong namespace.
  const QString foreground{
    QString::fromStdString(fview::style::formatHexColor(resolved.foreground))};
  const QString background{
    QString::fromStdString(fview::style::formatHexColor(resolved.background))};
  const QString fill{QStringLiteral("color: %1; background-color: %2; font-weight: %3; "
                                    "font-style: %4;")
                       .arg(foreground, background,
                            resolved.bold ? QStringLiteral("bold") : QStringLiteral("normal"),
                            resolved.italic ? QStringLiteral("italic")
                                            : QStringLiteral("normal"))};

  button->setText(QString::fromStdString(ownValue));
  button->setStyleSheet(
    QStringLiteral("QPushButton { %1 border: 1px solid %2; padding: 4px; outline: none; }"
                   "QPushButton:hover, QPushButton:pressed { %1 }"
                   "QPushButton:focus { %1 border: 2px solid %3; }")
      .arg(fill, background, foreground));
}

/// @brief Row label for an element. A switch with no default: adding an
///        ElementId without a label here fails the build (-Wswitch) instead of
///        silently producing an unlabelled row, which is the same guarantee
///        ELEMENT_WIRE_NAMES gets from its static_assert.
QString elementLabel(fview::style::ElementId element)
{
  using fview::style::ElementId;
  switch (element)
  {
  case ElementId::Text:              return SettingsDialog::tr("Text");
  case ElementId::Error:             return SettingsDialog::tr("Error");
  case ElementId::Incomplete:        return SettingsDialog::tr("Incomplete line");
  case ElementId::Title:             return SettingsDialog::tr("Title");
  case ElementId::Bookmark:          return SettingsDialog::tr("Bookmark");
  case ElementId::SearchMatch:       return SettingsDialog::tr("Search match");
  case ElementId::SearchMatchActive: return SettingsDialog::tr("Active search match");
  case ElementId::CurrentLine:       return SettingsDialog::tr("Current line");
  case ElementId::Selection:         return SettingsDialog::tr("Selection");
  case ElementId::Count:             break;  // not an element; never reaches a row
  }
  return {};
}

// Row order is presentation, so it lives here rather than in ElementId — the enum
// means identity and indexes ElementTable, the alpha array and StateSet, and making
// it carry UI order too would turn every cosmetic tweak into a model edit with a
// lockstep table (ELEMENT_WIRE_NAMES) to remember. Constantly-visible states first,
// the two match rows adjacent, diagnostics last.
constexpr std::array<fview::style::ElementId, fview::style::ELEMENT_COUNT> ROW_ORDER{
  fview::style::ElementId::Text,
  fview::style::ElementId::CurrentLine,
  fview::style::ElementId::Bookmark,
  fview::style::ElementId::SearchMatch,
  fview::style::ElementId::SearchMatchActive,
  fview::style::ElementId::Selection,
  fview::style::ElementId::Title,
  fview::style::ElementId::Incomplete,
  fview::style::ElementId::Error};

/// @brief Every element appears in ROW_ORDER exactly once.
/// @details guilinux/ is not compiled into fviewTests, so this cannot be a unit
///          test; a static_assert gives the same no-silent-omission guarantee at
///          compile time, the way everyElementHasAWireName() does in StyleModel.cpp.
///          Catches both an element left out and one listed twice.
constexpr bool rowOrderCoversEveryElement()
{
  std::array<bool, fview::style::ELEMENT_COUNT> seen{};
  for (const fview::style::ElementId element : ROW_ORDER)
  {
    const auto index{static_cast<size_t>(element)};
    if (fview::style::ELEMENT_COUNT <= index || seen[index])
    {
      return false;
    }
    seen[index] = true;
  }
  // NOLINTNEXTLINE(readability-use-anyofallof)
  for (const bool wasSeen : seen)
  {
    if (!wasSeen)
    {
      return false;
    }
  }
  return true;
}

static_assert(rowOrderCoversEveryElement(),
              "every ElementId needs exactly one row in ROW_ORDER");

/// @brief The states a row's sample is composed from — dialog data, not a model rule.
/// @details Text composes bare, since compose() already starts from the text element.
///          An active search match sets only its own bit: applySpan() clears the
///          inactive bit where spans overlap, so setting both would preview an
///          appearance no rendered line ever has. Switch with no default, same
///          build-time guarantee as elementLabel().
fview::style::StateSet sampleStatesFor(fview::style::ElementId element)
{
  using fview::style::ElementId;
  fview::style::StateSet states;
  switch (element)
  {
  case ElementId::Text:              break;
  case ElementId::Error:             states.set(static_cast<size_t>(ElementId::Error)); break;
  case ElementId::Incomplete:        states.set(static_cast<size_t>(ElementId::Incomplete)); break;
  case ElementId::Title:             states.set(static_cast<size_t>(ElementId::Title)); break;
  case ElementId::Bookmark:          states.set(static_cast<size_t>(ElementId::Bookmark)); break;
  case ElementId::SearchMatch:       states.set(static_cast<size_t>(ElementId::SearchMatch)); break;
  case ElementId::SearchMatchActive: states.set(static_cast<size_t>(ElementId::SearchMatchActive)); break;
  case ElementId::CurrentLine:       states.set(static_cast<size_t>(ElementId::CurrentLine)); break;
  case ElementId::Selection:         states.set(static_cast<size_t>(ElementId::Selection)); break;
  case ElementId::Count:             break;  // not an element; never reaches a row
  }
  return states;
}

}  // namespace

SettingsDialog::SettingsDialog(const fview::Settings& current,
                               std::vector<fview::SchemeChoice> schemes, QWidget* parent)
  : QDialog{parent}, _working{current}, _schemes{std::move(schemes)}
{
  setWindowTitle(tr("Settings"));
  setModal(true);

  auto* layout{new QVBoxLayout{this}};
  _tabs = new QTabWidget{this};
  layout->addWidget(_tabs);

  // Tab order matches the Windows dialog (guiwin32/dialogs/SettingsDialog.rc): Display,
  // Print, Formatting, General. General is last on both because it is the one tab a user
  // rarely opens, not because it is least important.
  buildDisplayTab();
  buildPrintTab();
  buildFormattingTab();
  buildGeneralTab();

  auto* buttons{new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this}};
  connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
  layout->addWidget(buttons);
}

void SettingsDialog::buildGeneralTab()
{
  auto* page{new QWidget{this}};
  auto* form{new QFormLayout{page}};

  _defaultFormatter = new QComboBox{page};
  _defaultFormatter->addItem(tr("Text"), QStringLiteral("text"));
  _defaultFormatter->addItem(tr("Hex Dump"), QStringLiteral("hex"));
  _defaultFormatter->addItem(tr("Strings"), QStringLiteral("strings"));
  const int index{_defaultFormatter->findData(
    QString::fromStdString(_working.defaultFormatter))};
  _defaultFormatter->setCurrentIndex(index < 0 ? 0 : index);
  form->addRow(tr("Default formatter:"), _defaultFormatter);

  _autowrap = new QCheckBox{tr("Autowrap on open"), page};
  _autowrap->setChecked(_working.autowrap);
  form->addRow(QString{}, _autowrap);

  _tabs->addTab(page, tr("General"));
}

void SettingsDialog::accept()
{
  _working.defaultFormatter = _defaultFormatter->currentData().toString().toStdString();
  _working.autowrap = _autowrap->isChecked();

  // One place to write, unlike the old model: there is no inheritance chain, so no
  // dual-write to both a default style and the "text" element to stop a stale
  // explicit override from shadowing the edit.
  // The font is not read back here, for the same reason the element styles below are not:
  // fviewqt::chooseFont() writes it straight into _working, so the summary shown on the tab
  // cannot drift from what is saved.
  _working.appearance.display.body.lineSpacing = static_cast<float>(_lineSpacing->value());
  _working.layout.display.showHorizontalScrollBar = _showHScrollBar->isChecked();

  // Element styles are not read back here: the grid writes them into _working as
  // they are edited, because the patches compose their preview from exactly the
  // values that will be saved. Cancel is still safe — _working is this dialog's
  // private copy and MainWindow reads result() only on Accepted.


  commitShownOptions();
  if (QString error; !validateOptions(error))
  {
    QMessageBox::warning(this, tr("Settings"), error);
    return;  // stay open; the user fixes the value or cancels
  }
  QDialog::accept();
}

void SettingsDialog::buildDisplayTab()
{
  auto* page{new QWidget{this}};
  // Two columns, same shape as PrintTab: controls on the left, a live preview on the
  // right that takes whatever room the controls do not need.
  auto* root{new QHBoxLayout{page}};
  auto* leftColumn{new QVBoxLayout{}};
  root->addLayout(leftColumn, 0);

  auto* form{new QFormLayout{}};
  leftColumn->addLayout(form);

  const fview::style::Surface& body{_working.appearance.display.body};
  const fview::style::FontSpec& font{body.font};

  // Family, size, weight and italic behind one Choose... button, as for every font
  // picker on either platform. The QFontComboBox this
  // replaces could not express an EMPTY family, which is what ships and means "resolve from
  // defaultFontFamilyChain()": it showed the first face alphabetically while the renderer
  // used the chain's, and accept() then wrote that back. So opening this tab and pressing
  // OK pinned a font nobody chose and destroyed the default by looking at it. Windows: guiwin32/dialogs/SettingsDialog.rc:122-124.
  _fontSummary = new QLineEdit{page};
  _fontSummary->setReadOnly(true);
  _fontSummary->setFocusPolicy(Qt::NoFocus);
  _fontSummary->setText(fviewqt::fontSummary(font));

  auto* fontRow{new QHBoxLayout{}};
  fontRow->addWidget(_fontSummary, 1);
  auto* chooseFontButton{new QPushButton{tr("Choose..."), page}};
  connect(chooseFontButton, &QPushButton::clicked, this, [this]
  {
    fview::style::Surface& body{_working.appearance.display.body};
    fview::style::ElementStyle& text{styleFor(body, fview::style::ElementId::Text)};

    // Family and size are the SURFACE's; bold and italic are the TEXT ELEMENT's. That
    // split is Windows' (guiwin32/dialogs/DisplayTab.cpp:402-414) and it is the one the
    // model supports: compose() seeds every element's bold and italic from Text and ORs
    // the active layers on top, so emphasis chosen here reaches every element — which is
    // what the colour patches show. Writing it to
    // Surface::font instead put it in a channel compose() does not read: the view went
    // bold, the patches and checkboxes did not, and unticking Text's Bold could not undo
    // it.
    fview::style::FontSpec seeded{body.font};
    seeded.weight = text.bold ? fviewqt::BOLD_WEIGHT : fviewqt::NORMAL_WEIGHT;
    seeded.italic = text.italic;

    // Monospaced only: every formatter's output is column-aligned, and a proportional
    // face destroys the alignment hex and strings depend on.
    if (!fviewqt::chooseFont(this, seeded, true))
    {
      return;
    }

    body.font.family = seeded.family;
    body.font.size   = seeded.size;
    // Left at the base deliberately. An intermediate weight is not expressible as a
    // checkbox, and keeping one here would make Text's Bold unable to turn it off.
    body.font.weight = fviewqt::NORMAL_WEIGHT;
    body.font.italic = false;

    text.bold   = fviewqt::BOLD_WEIGHT <= seeded.weight;
    text.italic = seeded.italic;

    _fontSummary->setText(fviewqt::fontSummary(body.font));
    syncElementRow(fview::style::ElementId::Text);
  });
  fontRow->addWidget(chooseFontButton);
  form->addRow(tr("Display font:"), fontRow);

  _lineSpacing = new QDoubleSpinBox{page};
  _lineSpacing->setRange(0.5, 3.0);
  _lineSpacing->setDecimals(2);
  _lineSpacing->setSingleStep(0.05);
  _lineSpacing->setValue(static_cast<double>(_working.appearance.display.body.lineSpacing));
  form->addRow(tr("Line spacing:"), _lineSpacing);

  _showHScrollBar = new QCheckBox{tr("Show horizontal scroll bar"), page};
  _showHScrollBar->setChecked(_working.layout.display.showHorizontalScrollBar);
  form->addRow(QString{}, _showHScrollBar);

  // The row folding family and size into one dialog freed. Matches the checkbox Windows'
  // Display tab has (SettingsDialog.rc:134); View > Show Titles stays alongside it and is
  // resynced by MainWindow::onToolsSettings() after OK.
  _showTitles = new QCheckBox{tr("Show titles"), page};
  _showTitles->setChecked(_working.layout.display.showTitles);
  connect(_showTitles, &QCheckBox::toggled, this, [this](bool checked)
  {
    _working.layout.display.showTitles = checked;
    // The preview draws the pinned band when this is on, so it has to repaint — a writing
    // control that skips the repaint looks like it does nothing.
    if (nullptr != _displayPreview)
    {
      _displayPreview->refresh();
    }
  });
  form->addRow(QString{}, _showTitles);

  // Below Show titles, for the same reason: the preview draws the
  // gutter, so its switch belongs beside the preview. View > Show Gutter is the other way to
  // it and is resynced by MainWindow::onToolsSettings() after OK.
  _showGutter = new QCheckBox{tr("Show gutter"), page};
  _showGutter->setChecked(_working.layout.display.showGutter);
  connect(_showGutter, &QCheckBox::toggled, this, [this](bool checked)
  {
    _working.layout.display.showGutter = checked;
    if (nullptr != _displayPreview)
    {
      _displayPreview->refresh();
    }
  });
  form->addRow(QString{}, _showGutter);

  // Built before buildElementGrid(): that call makes its own refreshRow() calls as it
  // populates each row, and refreshRow() refreshes this preview too.
  _displayPreview = new DisplayPreview{_working, page};
  _displayPreview->setMinimumSize(280, 200);
  root->addWidget(_displayPreview, 1);

  // Line spacing is written straight into _working as it is edited — matching how the
  // element grid already behaves, and how the Choose... button above does it — rather than
  // waiting for accept(), so the preview shows the change immediately. This is the Display
  // tab's half of the print-area-checkbox bug: a writing control that skips the
  // repaint looks like it does nothing.
  connect(_lineSpacing, &QDoubleSpinBox::valueChanged, this,
          [this](double value)
          {
            _working.appearance.display.body.lineSpacing = static_cast<float>(value);
            _displayPreview->refresh();
          });

  buildElementGrid(page, leftColumn);

  _tabs->addTab(page, tr("Display"));
}

// One row per element, in ROW_ORDER. Edits are written straight into _working
// and the row repainted, so the patch always shows what the element will render:
// the dialog owns a private copy and MainWindow reads result() only on Accepted,
// so Cancel discards the lot. There is deliberately no gutter row — the gutter is
// derived from Text (deriveGutterStyle()), not stored, so there is nothing to edit.
void SettingsDialog::buildElementGrid(QWidget* page, QVBoxLayout* pageLayout)
{
  using fview::style::ElementId;

  // Untitled: the box encloses the grid, and a patch showing #RRGGBB is self-evidently
  // clickable, so the heading said nothing the box does not. Dropped on both platforms
  // (SettingsDialog.rc:141). The COLUMN
  // headings below stay; Windows kept those (rc:143-147).
  auto* group{new QGroupBox{page}};
  auto* grid{new QGridLayout{group}};

  grid->addWidget(new QLabel{tr("Element"), group}, 0, 0);
  grid->addWidget(new QLabel{tr("Text"), group}, 0, 1);
  grid->addWidget(new QLabel{tr("Background"), group}, 0, 2);
  grid->addWidget(new QLabel{tr("Bold"), group}, 0, 3);
  grid->addWidget(new QLabel{tr("Italic"), group}, 0, 4);

  int row{0};
  for (const ElementId element : ROW_ORDER)
  {
    const auto index{static_cast<size_t>(element)};
    const fview::style::ElementStyle& style{styleFor(_working.appearance.display.body, element)};
    ++row;

    auto* label{new QLabel{elementLabel(element), group}};
    grid->addWidget(label, row, 0);
    _rowLabel[index] = label;

    auto* fgButton{new QPushButton{group}};
    fviewqt::fixColorPatchWidth(fgButton);
    connect(fgButton, &QPushButton::clicked, this, [this, element]
            { pickElementColor(element, ColorField::Foreground); });
    grid->addWidget(fgButton, row, 1);
    _fgPatch[index] = fgButton;

    auto* bgButton{new QPushButton{group}};
    fviewqt::fixColorPatchWidth(bgButton);
    connect(bgButton, &QPushButton::clicked, this, [this, element]
            { pickElementColor(element, ColorField::Background); });
    grid->addWidget(bgButton, row, 2);
    _bgPatch[index] = bgButton;

    auto* bold{new QCheckBox{group}};
    bold->setChecked(style.bold);
    connect(bold, &QCheckBox::toggled, this, [this, element](bool checked)
            {
              styleFor(_working.appearance.display.body, element).bold = checked;
              // Text seeds every row's composed bold (StyleComposer.cpp), so toggling IT
              // has to repaint every patch, not just its own — the same rule
              // syncElementRow already applies for the font dialog's path.
              element == ElementId::Text ? refreshAllRows() : refreshRow(element);
            });
    grid->addWidget(bold, row, 3);
    _boldCheck[index] = bold;

    auto* italic{new QCheckBox{group}};
    italic->setChecked(style.italic);
    connect(italic, &QCheckBox::toggled, this, [this, element](bool checked)
            {
              styleFor(_working.appearance.display.body, element).italic = checked;
              element == ElementId::Text ? refreshAllRows() : refreshRow(element);
            });
    grid->addWidget(italic, row, 4);
    _italicCheck[index] = italic;

    refreshRow(element);
  }

  // Air before the Bold column: sized to its contents, the Background
  // column put the Bold boxes ~15 px after its patches, where Windows has ~24 (14 DU) and
  // the Bold-to-Italic spacing already matched. Two digits of slack after the patch, which
  // stays left in its cell, make the gap the grid spacing plus that.
  const int digits{2 * QFontMetrics{group->font()}.horizontalAdvance(QLatin1Char('0'))};
  grid->setColumnMinimumWidth(2, _bgPatch[0]->minimumWidth() + digits);

  // The scheme row, last in the box. A picker, not a status: it lists
  // what can be loaded -- the built-ins, then the .colors files beside colors.json -- and
  // starts on FView. The patches above are the current colours; nothing here says where
  // they came from. Windows: guiwin32/dialogs/SettingsDialog.rc, the same row.
  ++row;
  _schemePicker = new QComboBox{group};
  for (const fview::SchemeChoice& choice : _schemes)
  {
    _schemePicker->addItem(QString::fromStdString(fview::schemeLabel(choice)));
  }
  auto* schemeLabel{new QLabel{tr("Display/print &schemes"), group}};
  schemeLabel->setBuddy(_schemePicker);
  auto* loadButton{new QPushButton{tr("&Load"), group}};
  connect(loadButton, &QPushButton::clicked, this, &SettingsDialog::loadScheme);
  grid->addWidget(schemeLabel, row, 0);
  grid->addWidget(_schemePicker, row, 1, 1, 2);
  grid->addWidget(loadButton, row, 3, 1, 2);

  pageLayout->addWidget(group);
}

void SettingsDialog::loadScheme()
{
  const int selected{_schemePicker->currentIndex()};
  if (selected < 0 || _schemes.size() <= static_cast<size_t>(selected))
  {
    return;
  }
  const fview::SchemeChoice& choice{_schemes[static_cast<size_t>(selected)]};
  const fview::ColorsRead read{fview::readScheme(choice)};
  if (read.outcome != fview::ColorsRead::Outcome::Loaded)
  {
    emit schemeNotLoaded(QString::fromStdString(fview::schemeNotLoadedText(choice, read)));
    return;
  }
  // Display and print together, ink only: the fonts and spacing stay as the tabs hold them.
  // Both tabs edit _working in place, so this one write reaches the Print tab too; it only
  // has to repaint.
  fview::adoptColors(read.colors, _working.appearance);
  for (const fview::style::ElementId element : ROW_ORDER)
  {
    const fview::style::ElementStyle& style{styleFor(_working.appearance.display.body, element)};
    const auto index{static_cast<size_t>(element)};
    const QSignalBlocker boldBlocker{_boldCheck[index]};
    const QSignalBlocker italicBlocker{_italicCheck[index]};
    _boldCheck[index]->setChecked(style.bold);
    _italicCheck[index]->setChecked(style.italic);
  }
  refreshAllRows();
  _printTab->refreshColors();
}

// Both patches in a row show the same composed style — that IS the element's
// appearance — and differ only in the stored value printed on their face.
/// Push an element's stored bold/italic back into its checkboxes, then repaint the row.
/// Only the font dialog needs this — every other edit originates AT a control, so the
/// control already agrees. Signals are blocked because setChecked() would otherwise run the
/// toggled lambda and write the value that was just written.
void SettingsDialog::syncElementRow(fview::style::ElementId element)
{
  const fview::style::ElementStyle& style{
    styleFor(_working.appearance.display.body, element)};
  const auto index{static_cast<size_t>(element)};

  if (nullptr != _boldCheck[index])
  {
    const QSignalBlocker blocker{_boldCheck[index]};
    _boldCheck[index]->setChecked(style.bold);
  }
  if (nullptr != _italicCheck[index])
  {
    const QSignalBlocker blocker{_italicCheck[index]};
    _italicCheck[index]->setChecked(style.italic);
  }

  // Every row, not just this one: Text is where compose() starts, so a change to it moves
  // every other element's appearance as well.
  refreshAllRows();
}

void SettingsDialog::refreshAllRows()
{
  for (const fview::style::ElementId each : ROW_ORDER)
  {
    refreshRow(each);
  }
}

void SettingsDialog::refreshRow(fview::style::ElementId element)
{
  const fview::style::Surface& body{_working.appearance.display.body};
  const fview::style::ElementStyle& style{styleFor(body, element)};
  const fview::style::ResolvedStyle resolved{compose(body, sampleStatesFor(element))};
  const auto index{static_cast<size_t>(element)};

  showColorPatch(_fgPatch[index], style.foreground, resolved);
  showColorPatch(_bgPatch[index], style.background, resolved);

  // The blended elements are the ones that look broken: pick a colour for the
  // current line and almost nothing happens, because only 15% of it survives the
  // wash. The recipe says that in six words — a paragraph explaining it went
  // unread and got in the way; the mix is the whole fact. Set here rather than where the
  // row is built, because a loaded scheme brings its own strengths.
  QString hint{};
  if (const float alpha{backgroundAlphaFor(body.layers, element)}; alpha < 1.0F)
  {
    const int percent{qRound(alpha * 100.0F)};
    hint = tr("%1% %2 + %3% text").arg(percent).arg(elementLabel(element).toLower()).arg(100 - percent);
  }
  for (QWidget* widget : {static_cast<QWidget*>(_rowLabel[index]), static_cast<QWidget*>(_fgPatch[index]),
                          static_cast<QWidget*>(_bgPatch[index])})
  {
    if (nullptr != widget)
    {
      widget->setToolTip(hint);
    }
  }

  _displayPreview->refresh();
}

void SettingsDialog::pickElementColor(fview::style::ElementId element, ColorField field)
{
  fview::style::ElementStyle& style{styleFor(_working.appearance.display.body, element)};
  std::string& target{field == ColorField::Foreground ? style.foreground : style.background};

  const QColor chosen{
    QColorDialog::getColor(QColor{QString::fromStdString(target)}, this)};
  if (chosen.isValid())
  {
    target = chosen.name(QColor::HexRgb).toUpper().toStdString();
    // Text's own colour seeds every row's composed foreground/background
    // (StyleComposer.cpp), so it has to repaint every patch, not just its own.
    element == fview::style::ElementId::Text ? refreshAllRows() : refreshRow(element);
  }
}

void SettingsDialog::buildPrintTab()
{
  _printTab = new PrintTab{_working.layout.page, _working.appearance.page, this};
  _tabs->addTab(_printTab, tr("Print"));
  connect(_printTab, &PrintTab::pageSetupRequested, this,
          &SettingsDialog::pageSetupRequested);
  connect(_printTab, &PrintTab::testPageRequested, this,
          &SettingsDialog::testPageRequested);
}

void SettingsDialog::adoptPageSettings(const fview::SheetLayout& page,
                                        const fview::PrinterSettings& printer)
{
  _working.layout.page.margins     = page.margins;
  _working.layout.page.size        = page.size;
  _working.layout.page.orientation = page.orientation;
  _working.printer                 = printer;
  _printTab->refreshPageSummary();
}

void SettingsDialog::buildFormattingTab()
{
  auto* page{new QWidget{this}};
  auto* layout{new QVBoxLayout{page}};

  _formatterSelect = new QComboBox{page};
  _formatterSelect->addItem(tr("Text"), QStringLiteral("text"));
  _formatterSelect->addItem(tr("Hex Dump"), QStringLiteral("hex"));
  _formatterSelect->addItem(tr("Strings"), QStringLiteral("strings"));
  layout->addWidget(_formatterSelect);

  _optionsTable = new QTableWidget{0, 2, page};
  _optionsTable->setHorizontalHeaderLabels({tr("Option"), tr("Value")});
  _optionsTable->horizontalHeader()->setStretchLastSection(true);
  _optionsTable->verticalHeader()->setVisible(false);
  layout->addWidget(_optionsTable);

  connect(_formatterSelect, &QComboBox::currentIndexChanged, this, [this]
  {
    commitShownOptions();
    loadOptions(_formatterSelect->currentData().toString().toStdString());
  });

  loadOptions(_formatterSelect->currentData().toString().toStdString());
  _tabs->addTab(page, tr("Formatting"));
}

void SettingsDialog::loadOptions(const std::string& formatterName)
{
  _shownFormatter = formatterName;
  _optionsTable->setRowCount(0);

  // Ask the formatter what options it *has*, rather than showing only what some
  // previous save happened to write. On a fresh settings file the stored map is
  // absent or partial, so reading it alone would show an option set that did not match
  // the formatter — keys missing entirely, and no defaults to edit. The stored values
  // are layered on top, so a user's saved choices still win. Mirrors
  // `guiwin32/dialogs/FormattingTab.cpp`.
  const auto formatter{fview::Manager::createFormatter(formatterName)};
  if (!formatter)
  {
    return;
  }

  if (const auto iter{_working.formatting.find(formatterName)};
      iter != _working.formatting.end() && !iter->second.options.empty())
  {
    formatter->setOptions(iter->second.options);
  }

  // getOptions() returns the formatter's normalized set, which can include the
  // '*'-prefixed ephemeral keys the GUI injects at runtime; those are never shown
  // and never written.
  auto options{formatter->getOptions()};
  fview::optionNames::removeRuntimeOptions(options);

  for (const auto& [key, value] : options)
  {
    const int row{_optionsTable->rowCount()};
    _optionsTable->insertRow(row);
    auto* nameItem{new QTableWidgetItem{QString::fromStdString(key)}};
    nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
    _optionsTable->setItem(row, 0, nameItem);
    _optionsTable->setItem(row, 1, new QTableWidgetItem{QString::fromStdString(value)});
  }
}

void SettingsDialog::commitShownOptions()
{
  if (_shownFormatter.empty())
  {
    return;
  }
  auto& options{_working.formatting[_shownFormatter].options};
  for (int row{0}; row < _optionsTable->rowCount(); ++row)
  {
    const std::string key{_optionsTable->item(row, 0)->text().toStdString()};
    options[key] = _optionsTable->item(row, 1)->text().toStdString();
  }
}

bool SettingsDialog::validateOptions(QString& error) const
{
  for (const auto& [formatterName, formatting] : _working.formatting)
  {
    for (const auto& [key, value] : formatting.options)
    {
      const QString type{optionType(key)};
      const QString qValue{QString::fromStdString(value)};
      bool ok{true};
      if (type == QStringLiteral("int"))
      {
        (void)qValue.toLongLong(&ok);
      }
      else if (type == QStringLiteral("bool"))
      {
        ok = qValue == QStringLiteral("true") || qValue == QStringLiteral("false");
      }
      if (!ok)
      {
        error = tr("%1 / %2: \"%3\" is not a valid %4")
                  .arg(QString::fromStdString(formatterName),
                       QString::fromStdString(key), qValue, type);
        return false;
      }
    }
  }
  return true;
}
