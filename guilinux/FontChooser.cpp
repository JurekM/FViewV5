#include "FontChooser.h"

#include "FontResolve.h"

#include <QFont>
#include <QFontDialog>

namespace fviewqt
{

QString fontSummary(const fview::style::FontSpec& spec)
{
  // The RESOLVED family: an empty one means "whatever the chain finds", and a summary
  // reading ", 10pt" tells the user nothing about what they will get.
  QString text{QStringLiteral("%1, %2pt")
                 .arg(QString::fromStdString(resolveFontFamily(spec.family)))
                 .arg(static_cast<double>(spec.size), 0, 'g', 3)};
  if (BOLD_WEIGHT <= spec.weight)
  {
    text += QStringLiteral(" bold");
  }
  if (spec.italic)
  {
    text += QStringLiteral(" italic");
  }
  return text;
}

bool chooseFont(QWidget* parent, fview::style::FontSpec& spec, bool monospacedOnly)
{
  // Resolved, so the dialog opens on the face that will actually be used rather than on
  // Qt's substitute for an empty name.
  QFont initial{QString::fromStdString(resolveFontFamily(spec.family))};
  initial.setPointSizeF(static_cast<double>(spec.size));
  initial.setWeight(static_cast<QFont::Weight>(spec.weight));
  initial.setItalic(spec.italic);

  QFontDialog::FontDialogOptions options{};
  if (monospacedOnly)
  {
    options |= QFontDialog::MonospacedFonts;
  }

  bool accepted{false};
  const QFont chosen{
    QFontDialog::getFont(&accepted, initial, parent, QObject::tr("Select Font"), options)};
  if (!accepted)
  {
    return false;
  }

  spec.family = chosen.family().toStdString();
  spec.size   = static_cast<float>(chosen.pointSizeF());
  spec.weight = static_cast<int>(chosen.weight());
  spec.italic = chosen.italic();
  return true;
}

}  // namespace fviewqt
