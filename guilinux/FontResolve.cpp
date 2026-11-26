// FontResolve.cpp
#include "FontResolve.h"

#include <QFontDatabase>
#include <QString>
#include <QStringList>

#include <vector>

#include <PlatformFont.h>  // common

std::string resolveFontFamily(const std::string& configured)
{
  // Unchecked, like the Win32 side and for the same reason: the value came from
  // QFontDialog, and answering with a different font than the one stored is how the
  // summary and the preview came to disagree on Windows.
  if (!configured.empty())
  {
    return configured;
  }

  const auto candidates{fview::style::defaultFontFamilyChain()};

  const QStringList installed{QFontDatabase::families()};
  for (const std::string& family : candidates)
  {
    if (installed.contains(QString::fromStdString(family), Qt::CaseInsensitive))
    {
      return family;
    }
  }

  // Nothing named is installed. The system's own fixed font still beats letting Qt
  // substitute something proportional behind our back.
  return QFontDatabase::systemFont(QFontDatabase::FixedFont).family().toStdString();
}
