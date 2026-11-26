#include "GotoDialog.h"

#include <SizeParse.h>

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

// The shared parser (common/SizeParse.h), as the command line reads one: "9.2G", "-4K" from
// the end, "0x1F40". Two hand-written parsers, one per platform, are what it replaced.
bool parseGotoOffset(const char* text, uint64_t fileSize, uint64_t& out)
{
  const auto size{fview::parseSize(text, true)};
  if (!size)
  {
    return false;
  }
  out = fview::resolveOffset(*size, fileSize);
  return true;
}

std::optional<uint64_t> showGotoDialog(QWidget* parent, uint64_t fileSize,
                                       uint64_t initialOffset)
{
  QDialog dialog{parent};
  dialog.setWindowTitle(QStringLiteral("Go To Offset"));

  auto* layout{new QVBoxLayout{&dialog}};

  // Windows' IDD_GOTO shape and order: prompt, edit, file size, buttons. Left to its
  // minimum the dialog was "cramped" and had
  // no prompt saying what the edit takes. The width is tied to the font rather than pixels
  // so a 24-character offset has room at any font size -- IDD_GOTO is 220 DU, about 55
  // average characters.
  dialog.setMinimumWidth(55 * dialog.fontMetrics().averageCharWidth());

  layout->addWidget(new QLabel{QStringLiteral("Offset: 4096, 1.5MB, 9G, 0x1F40, -4K from the end"), &dialog});

  auto* edit{new QLineEdit{&dialog}};
  edit->setMaxLength(24);
  edit->setText(QString::number(initialOffset));
  edit->selectAll();
  layout->addWidget(edit);

  const QString hexSize{QString::number(fileSize, 16).toUpper()};
  auto* sizeLabel{new QLabel{
    QStringLiteral("File size: %1  (0x%2)").arg(fileSize).arg(hexSize), &dialog}};
  layout->addWidget(sizeLabel);
  layout->addSpacing(dialog.fontMetrics().height() / 2);

  auto* buttons{new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog}};
  layout->addWidget(buttons);

  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

  auto updateOk{[edit, buttons, fileSize]
  {
    uint64_t dummy{};
    const QByteArray utf8{edit->text().toUtf8()};
    buttons->button(QDialogButtonBox::Ok)->setEnabled(parseGotoOffset(utf8.constData(), fileSize, dummy));
  }};
  QObject::connect(edit, &QLineEdit::textChanged, &dialog, updateOk);
  updateOk();

  if (dialog.exec() != QDialog::Accepted)
  {
    return std::nullopt;
  }

  uint64_t result{};
  const QByteArray utf8{edit->text().toUtf8()};
  if (!parseGotoOffset(utf8.constData(), fileSize, result))
  {
    return std::nullopt;  // unreachable while OK is gated, kept for safety
  }
  return result;
}
