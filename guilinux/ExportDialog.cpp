#include "ExportDialog.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace
{

/// The output-file row: a read-only path field plus Browse. Read-only for the same
/// reason Windows makes it read-only — the path comes from the file chooser, so it
/// cannot be half-typed, and OK's enabled state is a simple function of it.
struct OutputRow
{
  QLineEdit* path{nullptr};
  QPushButton* browse{nullptr};
};

OutputRow buildOutputGroup(QDialog& dialog, QVBoxLayout* layout)
{
  auto* group{new QGroupBox{QObject::tr("Output file"), &dialog}};
  auto* row{new QHBoxLayout{group}};

  OutputRow out{};
  out.path = new QLineEdit{group};
  out.path->setReadOnly(true);
  // An empty read-only field has a tiny sizeHint, which collapsed the whole dialog
  // to about the width of the Browse button. Size it for a path a user would
  // actually see, measured rather than guessed in pixels so it survives a
  // different font or DPI.
  constexpr int PATH_CHARS{56};
  out.path->setMinimumWidth(
    QFontMetrics{out.path->font()}.horizontalAdvance(QString{PATH_CHARS, QLatin1Char('x')}));
  out.browse = new QPushButton{QObject::tr("Browse..."), group};

  row->addWidget(out.path, 1);
  row->addWidget(out.browse);
  layout->addWidget(group);
  return out;
}

}  // namespace

std::optional<ExportParams> showExportDialog(QWidget* parent,
                                             const QString& currentFilePath,
                                             uint64_t visibleOffset,
                                             uint64_t selectionStart,
                                             uint64_t selectionBytes,
                                             size_t bookmarkCount)
{
  QDialog dialog{parent};
  dialog.setWindowTitle(QObject::tr("Export to File"));
  dialog.setModal(true);

  auto* layout{new QVBoxLayout{&dialog}};
  const OutputRow output{buildOutputGroup(dialog, layout)};

  auto* rangeGroup{new QGroupBox{QObject::tr("Range"), &dialog}};
  auto* rangeLayout{new QVBoxLayout{rangeGroup}};
  auto* entireFile{new QRadioButton{QObject::tr("Entire file"), rangeGroup}};
  auto* fromHere{new QRadioButton{QObject::tr("From current position"), rangeGroup}};
  auto* selection{new QRadioButton{QObject::tr("Selection"), rangeGroup}};
  auto* bookmarked{new QRadioButton{QObject::tr("Bookmarked lines"), rangeGroup}};
  rangeLayout->addWidget(entireFile);
  rangeLayout->addWidget(fromHere);
  rangeLayout->addWidget(selection);
  rangeLayout->addWidget(bookmarked);
  layout->addWidget(rangeGroup);

  entireFile->setChecked(true);
  // Same two guards as Windows: "from here" at offset 0 is just "entire file"
  // under another name, and "selection" needs a selection.
  fromHere->setEnabled(visibleOffset != 0);
  selection->setEnabled(selectionBytes != 0);
  bookmarked->setEnabled(bookmarkCount != 0);

  auto* buttons{new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog}};
  layout->addWidget(buttons);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

  // OK stays disabled until a destination exists — the same rule GotoDialog uses
  // for an unparseable offset, and it removes the "export to nowhere" case
  // entirely rather than validating it later.
  QPushButton* okButton{buttons->button(QDialogButtonBox::Ok)};
  okButton->setEnabled(false);

  QObject::connect(output.browse, &QPushButton::clicked, &dialog,
                   [&dialog, &currentFilePath, path = output.path, okButton]
  {
    // Seed the chooser beside the file being viewed, which is where an export
    // most often wants to land.
    const QString startDir{currentFilePath.isEmpty()
                             ? QString{}
                             : QFileInfo{currentFilePath}.absolutePath()};
    const QString chosen{QFileDialog::getSaveFileName(
      &dialog, QObject::tr("Export to File"), startDir,
      QObject::tr("Text files (*.txt);;All files (*)"))};
    if (!chosen.isEmpty())
    {
      path->setText(chosen);
      okButton->setEnabled(true);
    }
  });

  if (dialog.exec() != QDialog::Accepted)
  {
    return std::nullopt;
  }

  ExportParams params{};
  params.outputPath = output.path->text().toStdString();
  if (fromHere->isChecked())
  {
    params.startOffset = visibleOffset;
  }
  else if (selection->isChecked())
  {
    params.startOffset = selectionStart;
    params.bytesToProcess = selectionBytes;
  }
  else if (bookmarked->isChecked())
  {
    params.bookmarkedLines = true;
  }
  // Entire file leaves both at 0, which ExportJob reads as "no limits".

  return params;
}
