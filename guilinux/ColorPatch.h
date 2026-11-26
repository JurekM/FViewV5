#pragma once
// ColorPatch.h — one width for every colour patch on the Settings dialog's tabs.

#include <algorithm>

#include <QFont>
#include <QFontMetrics>
#include <QPushButton>
#include <QString>

namespace fviewqt
{
/// @brief Fix a colour patch's width to fit the widest "#RRGGBB" it could show, in bold
///        italic. A patch sized to its own text grew when its row turned bold or its value
///        got wider, and stretched the grid's column -- the whole tab shifted when the one
///        thing that is supposed to change without moving anything changed.
inline void fixColorPatchWidth(QPushButton* button)
{
  QFont font{button->font()};
  font.setBold(true);
  font.setItalic(true);
  const QFontMetrics metrics{font};
  int digit{0};
  for (const QChar character : QStringLiteral("0123456789ABCDEF"))
  {
    digit = std::max(digit, metrics.horizontalAdvance(character));
  }
  // Room for the face's padding and border on both sides, which the style sheets set.
  constexpr int FRAME{24};
  const int text{metrics.horizontalAdvance(QLatin1Char('#')) + 6 * digit};
  // Less two digits' width: the full allowance left the
  // patches wider than they need, crowding the Background patch against the Bold column.
  // One digit less passed the check -- no text clips, no column moves when a row turns bold
  // or italic; two is the trial now.
  button->setFixedWidth(text + FRAME - 2 * digit);
}
}  // namespace fviewqt
