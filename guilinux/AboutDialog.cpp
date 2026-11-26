#include "AboutDialog.h"

#include <filesystem>

#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFontMetrics>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>

#include <AppPaths.h>
#include <BuildInfo.h>

#include <SessionLog.h>

namespace
{

/// A path row: read-only, selectable, and monospaced. Read-only rather than a
/// QLabel because a path is the thing a user most wants to copy out of an About
/// box, and Windows uses read-only edits here for the same reason.
QLineEdit* pathField(QWidget* parent, const std::filesystem::path& path)
{
  // weakly_canonical matches the Win32 dialog: resolve '..' and symlinks so the
  // displayed path is the one a file manager would show, without requiring the
  // file to exist yet (it may not, before the first save).
  std::error_code errorCode{};
  const std::filesystem::path resolved{std::filesystem::weakly_canonical(path, errorCode)};

  auto* field{new QLineEdit{QString::fromStdString(
    (errorCode ? path : resolved).string()), parent}};
  field->setReadOnly(true);
  field->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  // Wide enough for a real path without scrolling — the release settings path is
  // already ~40 characters and a debug or /tmp log path runs longer. Measured in
  // the field's own (monospace) font rather than fixed pixels.
  constexpr int PATH_CHARS{56};
  field->setMinimumWidth(
    QFontMetrics{field->font()}.horizontalAdvance(QString{PATH_CHARS, QLatin1Char('x')}));
  field->setCursorPosition(0);
  return field;
}

}  // namespace

void showAboutDialog(QWidget* parent)
{
  QDialog dialog{parent};
  dialog.setWindowTitle(QObject::tr("About FView"));
  dialog.setModal(true);

  auto* layout{new QVBoxLayout{&dialog}};

  auto* title{new QLabel{QObject::tr("FView: File Text Display and Print Utility"), &dialog}};
  QFont titleFont{title->font()};
  titleFont.setBold(true);
  title->setFont(titleFont);
  layout->addWidget(title);

  // buildDescription() rather than a version resource: Windows reads its four-part
  // number out of the PE VERSIONINFO block, which has no Linux equivalent. The build
  // stamp is the documented About source and says more anyway — version, local dev
  // ordinal, commit (with -dirty), and build time.
  auto* version{new QLabel{QString::fromLatin1(fview::buildDescription()), &dialog}};
  version->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(version);

  auto* rule{new QFrame{&dialog}};
  rule->setFrameShape(QFrame::HLine);
  rule->setFrameShadow(QFrame::Sunken);
  layout->addWidget(rule);

  const fview::AppPaths paths{fview::getAppPaths()};
  auto* form{new QFormLayout{}};
  form->addRow(QObject::tr("Settings file:"), pathField(&dialog, paths.settingsFile));
  // Shown whether or not it exists: a user who never changes a colour never has one, and
  // this is where to look when they do. Named schemes are the .colors files beside it.
  form->addRow(QObject::tr("Colors file:"), pathField(&dialog, paths.colorsFile));
  form->addRow(QObject::tr("Bookmarks file:"), pathField(&dialog, paths.bookmarksFile));
  form->addRow(QObject::tr("Log file:"), pathField(&dialog, fview::sessionLogPath()));
  layout->addLayout(form);

  auto* buttons{new QDialogButtonBox{QDialogButtonBox::Ok, &dialog}};
  layout->addWidget(buttons);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);

  dialog.exec();
}
