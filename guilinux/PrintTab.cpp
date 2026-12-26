#include "PrintTab.h"
#include "FontChooser.h"

#include "ColorPatch.h"
#include "PrintPreview.h"

#include <array>

#include <PrintStyle.h>  // common — fview::elementStyle(), the production emphasis rule

#include <QCheckBox>
#include <QColorDialog>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QVBoxLayout>

namespace
{

/// Layout breathing room. Qt's defaults pack a form tightly enough that the left column read
/// as cramped beside the preview; these are the three numbers that fixed it.
constexpr int HEADING_GAP_PX{4};         ///< under the element box
constexpr int ROW_GAP_PX{8};             ///< between rows of any grid
constexpr int LABEL_COLUMN_PX{110};      ///< floor under a label column, so value boxes align

/// Placeholders the header and footer accept, offered by the "..." button. The first group
/// is expanded per page by fview::expandPlaceholders(); the second splits a line into
/// left/centre/right sections (common/PrintHeaderText.h).
constexpr std::array<const char*, 7> PLACEHOLDERS{
  "{filename}", "{filepath}", "{directory}", "{date}", "{time}", "{page}", "{pages}"};
constexpr std::array<const char*, 3> SECTION_MARKERS{"{LEFT}", "{CENTER}", "{RIGHT}"};

/// A printed element as this tab edits it. Accessors rather than pointers-to-member because
/// the header/footer row reaches *into* headerFont, which a pointer-to-member cannot
/// traverse, and because its Bold maps onto an int weight rather than a bool.
struct PrintElementRow
{
  const char* label{nullptr};
  /// true: the row edits the FURNITURE surface -- its colour, and its font's own weight and
  /// slant, because the band is one run and its Bold and Italic are a view of that font
  /// rather than overrides beside it. false: it edits one element of the body surface.
  bool furniture{false};
  /// The body element, or Text for the furniture colour.
  fview::style::ElementId element{};
};

/// Row order is dialog data, not model data -- the same rule as the Display
/// grid's ROW_ORDER. It follows the Windows tab's order with header/footer added on top.
/// Labels are QT_TR_NOOP because the table is constexpr at namespace scope, long before a
/// QObject exists to translate through; tr() is applied at the use site.
///
/// Both sides are style::Surface, so a row is just a surface and an element id.
constexpr std::array<PrintElementRow, 6> PRINT_ROWS{{
  {.label = QT_TR_NOOP("Header/footer"),
   .furniture = true,  .element = fview::style::ElementId::Text},
  {.label = QT_TR_NOOP("Title line"),    .furniture = false,
   .element = fview::style::ElementId::Title},
  {.label = QT_TR_NOOP("Body text"),     .furniture = false,
   .element = fview::style::ElementId::Text},
  {.label = QT_TR_NOOP("Bookmark"),      .furniture = false,
   .element = fview::style::ElementId::Bookmark},
  {.label = QT_TR_NOOP("Incomplete"),    .furniture = false,
   .element = fview::style::ElementId::Incomplete},
  {.label = QT_TR_NOOP("Error"),         .furniture = false,
   .element = fview::style::ElementId::Error},
}};

/// The element style a row edits.
[[nodiscard]] fview::style::ElementStyle& rowStyle(fview::style::Appearance::Page& ink,
                                                    const PrintElementRow& row)
{
  return styleFor(row.furniture ? ink.furniture : ink.body, row.element);
}

[[nodiscard]] bool rowIsBold(const fview::style::Appearance::Page& ink,
                             const PrintElementRow& row)
{
  return row.furniture ? fviewqt::BOLD_WEIGHT <= ink.furniture.font.weight
                       : styleFor(ink.body, row.element).bold;
}

void setRowBold(fview::style::Appearance::Page& ink, const PrintElementRow& row, bool bold)
{
  if (row.furniture)
  {
    ink.furniture.font.weight = bold ? fviewqt::BOLD_WEIGHT : fviewqt::NORMAL_WEIGHT;
  }
  else
  {
    styleFor(ink.body, row.element).bold = bold;
  }
}

[[nodiscard]] bool rowIsItalic(const fview::style::Appearance::Page& ink,
                               const PrintElementRow& row)
{
  return row.furniture ? ink.furniture.font.italic
                       : styleFor(ink.body, row.element).italic;
}

void setRowItalic(fview::style::Appearance::Page& ink, const PrintElementRow& row, bool italic)
{
  if (row.furniture)
  {
    ink.furniture.font.italic = italic;
  }
  else
  {
    styleFor(ink.body, row.element).italic = italic;
  }
}

/// The row Page Body's font dialog and elementStyle() (PrintStyle.cpp) both treat as the
/// base every other body row ORs its own emphasis onto -- Body text, not the furniture row,
/// whose Text element belongs to a different surface entirely.
[[nodiscard]] bool isBodyBase(const PrintElementRow& row)
{
  return !row.furniture && row.element == fview::style::ElementId::Text;
}

[[nodiscard]] QLineEdit* makeReadOnlyField(QWidget* parent)
{
  auto* field{new QLineEdit{parent}};
  field->setReadOnly(true);
  field->setFocusPolicy(Qt::NoFocus);
  return field;
}

/// @param bold, italic the RESOLVED emphasis (fview::elementStyle()), not the row's own
///        stored override -- the patch has to show what will actually print, which is
///        Body text's emphasis ORed in, the same as the sheet and the preview.
void showColorButton(QPushButton* button, const std::string& hex, bool bold, bool italic)
{
  const QString colour{QString::fromStdString(hex)};
  button->setText(colour.toUpper());
  // Printed text is ink on paper, so the button shows the ink on white rather than a
  // block of the colour: a solid patch would show something that never prints.
  button->setStyleSheet(
    QStringLiteral("color: %1; background-color: #FFFFFF; font-weight: %2; font-style: %3;")
      .arg(colour, bold ? QStringLiteral("bold") : QStringLiteral("normal"),
           italic ? QStringLiteral("italic") : QStringLiteral("normal")));
}

}  // namespace

PrintTab::PrintTab(fview::SheetLayout& page, fview::style::Appearance::Page& ink, QWidget* parent)
  : QWidget{parent}, _page{page}, _ink{ink}
{
  auto* root{new QGridLayout{this}};
  root->setHorizontalSpacing(24);

  buildFonts(root);
  buildHeaderFooter(root);
  buildPageLayoutRow(root);
  buildColors(root);
  buildPreview(root);

  // The control column holds a floor so the font summaries and colour grid are not squeezed
  // to their sizeHints; the preview takes every remaining pixel, horizontally and
  // vertically, so it grows with the dialog rather than the controls doing so.
  // The two halves are meant to look even. The control column asks for only what it needs;
  // the preview holds its own floor (PrintPreview's minimum size) and takes the rest.
  root->setColumnMinimumWidth(0, 390);
  root->setColumnStretch(0, 0);
  root->setColumnStretch(1, 1);
  root->setRowStretch(2, 1);
}

// Family, size, weight and italic all live behind one "Choose..." button, as they do on
// Windows (guiwin32/dialogs/PrintTab.cpp:206-250, which opens ChooseFontW). Four separate
// widgets per font cost ten rows of this tab and still could not express a weight between
// Normal and Bold; QFontDialog expresses the whole 100-1000 scale in one line.
void PrintTab::buildFonts(QGridLayout* root)
{
  auto* column{new QVBoxLayout{}};

  auto* grid{new QGridLayout{}};
  grid->setVerticalSpacing(ROW_GAP_PX);
  grid->setColumnStretch(1, 1);
  // A floor under the label column so the value boxes start at a consistent x and are not
  // jammed against their labels.
  grid->setColumnMinimumWidth(0, LABEL_COLUMN_PX);
  // A font summary is long ("Nimbus Mono PS, 10pt bold italic"); without a floor the field
  // shrinks to its own tiny sizeHint and shows the middle of the string.
  grid->setColumnMinimumWidth(1, 200);

  // "&", not "&&": the ampersand is escaped in guiwin32's .rc because Win32 reads it as
  // a mnemonic, but a QLabel with no buddy does not, so "&&" printed literally.
  grid->addWidget(new QLabel{tr("Header & Footer"), this}, 0, 0);
  _headerFontSummary = makeReadOnlyField(this);
  _headerFontSummary->setText(fviewqt::fontSummary(_ink.furniture.font));
  grid->addWidget(_headerFontSummary, 0, 1);
  auto* headerChoose{new QPushButton{tr("Choose..."), this}};
  connect(headerChoose, &QPushButton::clicked, this,
          [this] { chooseFont(_ink.furniture.font, false, _headerFontSummary); });
  grid->addWidget(headerChoose, 0, 2);

  grid->addWidget(new QLabel{tr("Page Body"), this}, 1, 0);
  _bodyFontSummary = makeReadOnlyField(this);
  _bodyFontSummary->setText(fviewqt::fontSummary(_ink.body.font));
  grid->addWidget(_bodyFontSummary, 1, 1);
  auto* bodyChoose{new QPushButton{tr("Choose..."), this}};
  // Monospaced only: printed body text is column-aligned, and a proportional face destroys
  // the alignment every formatter produces.
  connect(bodyChoose, &QPushButton::clicked, this, [this] { chooseBodyFont(); });
  grid->addWidget(bodyChoose, 1, 2);

  column->addLayout(grid);
  root->addLayout(column, 0, 0, Qt::AlignTop);
}

// The page body font, with its emphasis routed to the BODY TEXT element rather than to the
// FontSpec — the Display tab's model: all is derived from Body text, so it is the natural
// target.
//
// The five body rows are element styles, so a bold written to FontSpec::weight reached the
// print path (elementStyle() ORs the surface font in) but not the colour patches (which
// render compose(), and compose() does not read the surface font). The grid said upright and
// the sheet came out bold. Writing to Body text instead puts it where BOTH resolvers look —
// compose() seeds from Text, and elementStyle() now does too.
//
// The header/footer font is deliberately NOT changed to match: the furniture surface has no
// element rows of its own, and its row's Bold and Italic ARE that font's weight and italic
// (rowIsBold()), so the two already agree there.
void PrintTab::chooseBodyFont()
{
  fview::style::ElementStyle& text{styleFor(_ink.body, fview::style::ElementId::Text)};

  fview::style::FontSpec seeded{_ink.body.font};
  seeded.weight = text.bold ? fviewqt::BOLD_WEIGHT : fviewqt::NORMAL_WEIGHT;
  seeded.italic = text.italic;

  // Monospaced only: printed body text is column-aligned, and a proportional face destroys
  // the alignment every formatter produces.
  if (!fviewqt::chooseFont(this, seeded, true))
  {
    return;
  }

  _ink.body.font.family = seeded.family;
  _ink.body.font.size   = seeded.size;
  // Left at the base, as on the Display tab: an intermediate weight is not expressible as a
  // checkbox, and keeping one here would make Body text's Bold unable to turn it off.
  _ink.body.font.weight = fviewqt::NORMAL_WEIGHT;
  _ink.body.font.italic = false;

  text.bold   = fviewqt::BOLD_WEIGHT <= seeded.weight;
  text.italic = seeded.italic;

  _bodyFontSummary->setText(fviewqt::fontSummary(_ink.body.font));
  // Every row: Body text is the base the others sit on, so its change moves all of them.
  refreshAllRows();
  refreshPreview();
}

void PrintTab::chooseFont(fview::style::FontSpec& spec, bool monospacedOnly, QLineEdit* summary)
{
  if (!fviewqt::chooseFont(this, spec, monospacedOnly))
  {
    return;
  }
  summary->setText(fviewqt::fontSummary(spec));

  // The header/footer colour row's Bold and Italic are a second view of the furniture
  // font's weight and italic, so a change made in the dialog has to show there too. The
  // body font has no such row — its colour comes from the per-element fields, not the font.
  if (&spec == &_ink.furniture.font)
  {
    refreshRow(0);
  }
  refreshPreview();
}

void PrintTab::buildHeaderFooter(QGridLayout* root)
{
  auto* column{new QVBoxLayout{}};
  auto* grid{new QGridLayout{}};
  grid->setVerticalSpacing(ROW_GAP_PX);
  grid->setColumnStretch(1, 1);

  _showHeader = new QCheckBox{tr("Print Header"), this};
  _showHeader->setChecked(_page.header.show);
  connect(_showHeader, &QCheckBox::toggled, this,
          [this](bool checked) { _page.header.show = checked; refreshPreview(); });
  grid->addWidget(_showHeader, 0, 0);
  _headerText = new QLineEdit{QString::fromStdString(_page.header.text), this};
  connect(_headerText, &QLineEdit::textChanged, this, [this](const QString& text)
          { _page.header.text = text.toStdString(); refreshPreview(); });
  grid->addWidget(_headerText, 0, 1);
  grid->addWidget(makePlaceholderButton(_headerText), 0, 2);

  _showFooter = new QCheckBox{tr("Print Footer"), this};
  _showFooter->setChecked(_page.footer.show);
  connect(_showFooter, &QCheckBox::toggled, this,
          [this](bool checked) { _page.footer.show = checked; refreshPreview(); });
  grid->addWidget(_showFooter, 1, 0);
  _footerText = new QLineEdit{QString::fromStdString(_page.footer.text), this};
  connect(_footerText, &QLineEdit::textChanged, this, [this](const QString& text)
          { _page.footer.text = text.toStdString(); refreshPreview(); });
  grid->addWidget(_footerText, 1, 1);
  grid->addWidget(makePlaceholderButton(_footerText), 1, 2);

  column->addLayout(grid);
  root->addLayout(column, 0, 1, Qt::AlignTop);
}

// A menu of the accepted placeholders, inserted at the caret — the same affordance as the
// Windows tab's "..." button. It replaces the long tooltip this tab used to carry, which
// listed the same strings but could not put one into the field.
QPushButton* PrintTab::makePlaceholderButton(QLineEdit* target)
{
  auto* button{new QPushButton{tr("..."), this}};
  button->setToolTip(tr("Insert a placeholder at the cursor"));

  auto* menu{new QMenu{button}};
  for (const char* placeholder : PLACEHOLDERS)
  {
    const QString text{QString::fromUtf8(placeholder)};
    menu->addAction(text, target, [target, text] { target->insert(text); });
  }
  menu->addSeparator();
  for (const char* marker : SECTION_MARKERS)
  {
    const QString text{QString::fromUtf8(marker)};
    menu->addAction(text, target, [target, text] { target->insert(text); });
  }

  button->setMenu(menu);
  return button;
}

// Margins are displayed, never edited here: Page Setup is the only printer-aware place and
// therefore the only one that knows what this driver accepts. Windows does the same
// (guiwin32/dialogs/PrintTab.cpp:186, :258-269).
void PrintTab::buildPageLayoutRow(QGridLayout* root)
{
  auto* row{new QHBoxLayout{}};
  row->addWidget(new QLabel{tr("Page layout"), this});
  row->addSpacing(12);

  _pageSummary = new QLabel{this};
  _pageSummary->setTextFormat(Qt::PlainText);
  row->addWidget(_pageSummary);
  refreshPageSummary();
  row->addStretch();

  auto* pageSetup{new QPushButton{tr("Page Setup..."), this}};
  connect(pageSetup, &QPushButton::clicked, this, &PrintTab::pageSetupRequested);
  row->addWidget(pageSetup);

  auto* testPage{new QPushButton{tr("Print Test Page"), this}};
  testPage->setToolTip(tr("Prints one page showing where the margins actually land."));
  connect(testPage, &QPushButton::clicked, this, &PrintTab::testPageRequested);
  row->addWidget(testPage);

  root->addLayout(row, 1, 0, 1, 2);
}

void PrintTab::refreshPageSummary()
{
  _pageSummary->setText(
    tr("%1 · %2 · margins L %3, T %4, R %5, B %6")
      .arg(_page.size.empty() ? tr("(printer default)")
                                      : QString::fromStdString(_page.size),
           _page.orientation.empty() ? tr("(printer default)")
                                      : QString::fromStdString(_page.orientation))
      .arg(static_cast<double>(_page.margins.left),   0, 'f', 2)
      .arg(static_cast<double>(_page.margins.top),    0, 'f', 2)
      .arg(static_cast<double>(_page.margins.right),  0, 'f', 2)
      .arg(static_cast<double>(_page.margins.bottom), 0, 'f', 2));
}

// One row per printed element, editing _print in place. The Bold column is the only cell
// with a rule worth stating, and it applies to the header/footer row alone:
//
//   * checked means 700 <= weight, so a stored 600 shows UNCHECKED rather than checked and
//     doomed — the state the user sees is the one the printer will use;
//   * toggling writes exactly 700 or 400, which is a deliberate click, not silent damage;
//   * it writes only on toggle, never on load, so opening this dialog and pressing OK
//     leaves an unusual weight chosen in the font dialog exactly as it was.
//
// The other five rows have their own bool fields (Settings.h: "overrides — bodyFont
// weight/italic is the base"), so nothing else on this tab shares a value with the font
// dialog.
void PrintTab::buildColors(QGridLayout* root)
{
  auto* column{new QVBoxLayout{}};

  // The page options come FIRST, above the element box: they apply to the page, not to the
  // elements, and standing between the page-layout row and the box is what says so. Order
  // and wording follow guiwin32/dialogs/SettingsDialog.rc:348-357.
  // Same column geometry as the fonts grid above — LABEL_COLUMN_PX for the labels, a floor
  // under the value column — so every label and every control on this tab lines up in one
  // pair of columns. As a bare QHBoxLayout this row sized itself and matched nothing. The checkboxes sit in the VALUE column, not the label column,
  // which is where Windows puts them too (SettingsDialog.rc:355 — x=63, the value column).
  auto* options{new QGridLayout{}};
  options->setVerticalSpacing(ROW_GAP_PX);
  options->setColumnMinimumWidth(0, LABEL_COLUMN_PX);
  options->setColumnMinimumWidth(1, 200);
  options->setColumnStretch(2, 1);

  options->addWidget(new QLabel{tr("Line spacing"), this}, 0, 0);
  _lineSpacing = new QDoubleSpinBox{this};
  // The Display tab's range, deliberately: a floor below 1.0 exists because a font with
  // heavy internal leading cannot be tightened any other way, and that is a property of
  // the FONT, not of the medium — so it applies to paper as much as to screen. Windows uses the same range.
  _lineSpacing->setRange(0.5, 3.0);
  _lineSpacing->setSingleStep(0.05);
  _lineSpacing->setDecimals(2);
  _lineSpacing->setValue(static_cast<double>(_ink.body.lineSpacing));
  connect(_lineSpacing, &QDoubleSpinBox::valueChanged, this,
          [this](double value)
          { _ink.body.lineSpacing = static_cast<float>(value); refreshPreview(); });
  options->addWidget(_lineSpacing, 0, 1);

  // "on every page", not just "Show titles": the Display tab has a checkbox of that name,
  // and the two edit different flags — one pins the band above the
  // scrolling view, this one repeats it on every sheet. Windows: rc:355.
  _showTitles = new QCheckBox{tr("Show titles on every page"), this};
  _showTitles->setChecked(_page.showTitles);
  connect(_showTitles, &QCheckBox::toggled, this,
          [this](bool checked) { _page.showTitles = checked; refreshPreview(); });
  options->addWidget(_showTitles, 1, 1);

  _showPrintAreaBox = new QCheckBox{tr("Outline the print area"), this};
  _showPrintAreaBox->setChecked(_page.showPrintAreaBox);
  _showPrintAreaBox->setToolTip(tr("Draws a faint rectangle showing where text can go. "
                                   "Useful when tuning margins."));
  // Refreshes like every other control here: the preview draws the outline so the checkbox
  // has a visible effect, and one that skipped the repaint would appear to work only once
  // some *other* control forced one.
  connect(_showPrintAreaBox, &QCheckBox::toggled, this,
          [this](bool checked) { _page.showPrintAreaBox = checked; refreshPreview(); });
  options->addWidget(_showPrintAreaBox, 2, 1);

  column->addLayout(options);
  column->addSpacing(12);

  // The elements, boxed and with no heading over them. The box encloses the grid and a
  // button showing #RRGGBB is self-evidently clickable, so a "Page Foreground Colors"
  // label above it said nothing the box does not. The COLUMN headings stay — Windows kept those
  // (rc:379-382); only the heading that names the group went.
  auto* group{new QGroupBox{this}};
  auto* grid{new QGridLayout{group}};
  grid->setVerticalSpacing(ROW_GAP_PX);
  grid->setColumnMinimumWidth(0, LABEL_COLUMN_PX);
  grid->setColumnMinimumWidth(1, 110);
  // The two checkbox columns need a floor of their own: sized to a bare checkbox they are
  // narrower than their own headings, which then run together as "BoldItalic".
  grid->setColumnMinimumWidth(2, 56);
  grid->setColumnMinimumWidth(3, 56);
  grid->addWidget(new QLabel{tr("Element"), group}, 0, 0);
  // Headings left-aligned over their controls, and "Color" in American spelling, as on
  // Windows and on the Display tab.
  grid->addWidget(new QLabel{tr("Color"), group}, 0, 1);
  grid->addWidget(new QLabel{tr("Bold"), group}, 0, 2);
  grid->addWidget(new QLabel{tr("Italic"), group}, 0, 3);
  grid->setColumnStretch(4, 1);

  _rowColor.assign(PRINT_ROWS.size(), nullptr);
  _rowBold.assign(PRINT_ROWS.size(), nullptr);
  _rowItalic.assign(PRINT_ROWS.size(), nullptr);

  for (size_t row{0}; row < PRINT_ROWS.size(); ++row)
  {
    const int gridRow{static_cast<int>(row) + 1};
    grid->addWidget(new QLabel{tr(PRINT_ROWS[row].label), group}, gridRow, 0);

    auto* colour{new QPushButton{group}};
    fviewqt::fixColorPatchWidth(colour);
    connect(colour, &QPushButton::clicked, this, [this, row] { pickRowColor(row); });
    grid->addWidget(colour, gridRow, 1);
    _rowColor[row] = colour;

    // refreshFontSummaries() after each, not just refreshPreview(): the header/footer row's
    // Bold and Italic ARE the furniture FONT's weight and italic (see rowIsBold()), not an
    // element style, so toggling them changes what the summary above should read. The font
    // dialog already refreshed the checkboxes in the other direction; this is the return
    // leg.
    // Each toggle has to repaint the patch(es) too, not just the preview -- and for Body
    // text, every OTHER row's patch as well, since elementStyle() ORs its emphasis into
    // theirs (the same rule chooseBodyFont() already applies for the font-dialog path).
    auto* bold{new QCheckBox{group}};
    connect(bold, &QCheckBox::toggled, this, [this, row](bool checked)
            {
              setRowBold(_ink, PRINT_ROWS[row], checked);
              refreshFontSummaries();
              isBodyBase(PRINT_ROWS[row]) ? refreshAllRows() : refreshRow(row);
              refreshPreview();
            });
    grid->addWidget(bold, gridRow, 2);
    _rowBold[row] = bold;

    auto* italic{new QCheckBox{group}};
    connect(italic, &QCheckBox::toggled, this, [this, row](bool checked)
            {
              setRowItalic(_ink, PRINT_ROWS[row], checked);
              refreshFontSummaries();
              isBodyBase(PRINT_ROWS[row]) ? refreshAllRows() : refreshRow(row);
              refreshPreview();
            });
    grid->addWidget(italic, gridRow, 3);
    _rowItalic[row] = italic;

    refreshRow(row);
  }
  // No "From Display": the same element means
  // different things on the two media -- on screen a bookmark is a tint over the line, on
  // paper only ink -- so copying one onto the other copied a meaning that did not travel.
  // The row below the elements takes the slack, so they stay together while the box grows.
  grid->setRowStretch(static_cast<int>(PRINT_ROWS.size()) + 1, 1);

  // The box grows to the preview's depth rather than stopping at its contents, so the two
  // columns end on one line. The column drops Qt::AlignTop for the same reason — with it,
  // the box could never take the extra height.
  group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  column->addWidget(group, 1);

  root->addLayout(column, 2, 0);
}

void PrintTab::refreshRow(size_t row)
{
  const PrintElementRow& spec{PRINT_ROWS[row]};
  // The same function the printed page and the preview call: elementStyle() ORs Body
  // text's (or, for the furniture row, the header/footer font's) emphasis in, so the
  // patch cannot show upright for an element that will print bold.
  const fview::PrintRunStyle resolved{
    fview::elementStyle(spec.furniture ? _ink.furniture : _ink.body, spec.element)};
  showColorButton(_rowColor[row], rowStyle(_ink, spec).foreground, resolved.bold, resolved.italic);

  // setChecked() would fire toggled() and write back what we just read — harmless for the
  // bool rows, but on the header/footer row it would collapse an unusual weight to 400/700
  // the moment the font dialog set one. Blocking signals keeps the display-only refresh
  // display-only.
  const QSignalBlocker boldBlocker{_rowBold[row]};
  const QSignalBlocker italicBlocker{_rowItalic[row]};
  _rowBold[row]->setChecked(rowIsBold(_ink, spec));
  _rowItalic[row]->setChecked(rowIsItalic(_ink, spec));
}

void PrintTab::refreshColors()
{
  refreshAllRows();
  refreshPreview();
}

void PrintTab::refreshAllRows()
{
  for (size_t row{0}; row < PRINT_ROWS.size(); ++row)
  {
    refreshRow(row);
  }
}

void PrintTab::pickRowColor(size_t row)
{
  std::string& target{rowStyle(_ink, PRINT_ROWS[row]).foreground};
  const QColor chosen{QColorDialog::getColor(QColor{QString::fromStdString(target)}, this)};
  if (chosen.isValid())
  {
    target = chosen.name(QColor::HexRgb).toUpper().toStdString();
    refreshRow(row);
    refreshPreview();
  }
}

// The panel renders the canned sample document through the production print engine, which
// is what replaced the per-row sample cells: those showed one line per colour and could
// never show the elements in relation to each other, which is the thing worth previewing.
void PrintTab::buildPreview(QGridLayout* root)
{
  _preview = new PrintPreview{_page, _ink, this};
  root->addWidget(_preview, 2, 1);
}

// Every control on this tab writes into _print as it is edited, so a repaint is all the
// preview ever needs — it re-reads the settings on each paintEvent. One call, from one
// place, rather than each handler knowing what the preview cares about.
/// Both font summaries, re-read from the surfaces. Called wherever something OTHER than the
/// font dialog can change a font — today that is the header/footer row's Bold and Italic
/// checkboxes, which edit the furniture font's weight and italic directly.
void PrintTab::refreshFontSummaries()
{
  if (nullptr != _headerFontSummary)
  {
    _headerFontSummary->setText(fviewqt::fontSummary(_ink.furniture.font));
  }
  if (nullptr != _bodyFontSummary)
  {
    _bodyFontSummary->setText(fviewqt::fontSummary(_ink.body.font));
  }
}

void PrintTab::refreshPreview()
{
  if (nullptr != _preview)
  {
    _preview->update();
  }
}
