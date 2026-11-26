#include "FindBar.h"

#include <initializer_list>


#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QFontMetrics>
#include <QPushButton>

namespace
{

/// @brief A bar button as wide as its label needs, with a tooltip.
/// @details Qt styles give a push button a minimum of about 80 px whatever its text, which
///          is what made the bar look busy. The width is
///          the label plus a character and a half each side -- the mnemonic's & takes no
///          room, so it is stripped before measuring. The tooltips are the only place the
///          UI says F3, Shift+F3 and Escape work here; Windows uses the same wording.
QPushButton* barButton(const QString& label, const QString& tooltip, QWidget* parent)
{
  auto* button{new QPushButton{label, parent}};
  const QFontMetrics metrics{button->fontMetrics()};
  const int width{metrics.horizontalAdvance(QString{label}.remove(QLatin1Char{'&'}))
                  + 3 * metrics.averageCharWidth()};
  button->setFixedWidth(width);
  button->setToolTip(tooltip);
  return button;
}

}  // namespace

FindBar::FindBar(QWidget* parent)
  : QWidget{parent}
{
  auto* layout{new QHBoxLayout{this}};
  layout->setContentsMargins(4, 2, 4, 2);

  layout->addWidget(new QLabel{tr("Find:"), this});

  _edit = new QLineEdit{this};
  layout->addWidget(_edit, 1);
  connect(_edit, &QLineEdit::returnPressed, this, &FindBar::findNextRequested);

  _matchCase = new QCheckBox{tr("Match &case"), this};
  layout->addWidget(_matchCase);

  _prev = barButton(tr("&Previous"), tr("Find previous (Shift+F3)"), this);
  layout->addWidget(_prev);
  connect(_prev, &QPushButton::clicked, this, &FindBar::findPrevRequested);

  _next = barButton(tr("&Next"), tr("Find next (F3 or Enter)"), this);
  _next->setDefault(true);
  layout->addWidget(_next);
  connect(_next, &QPushButton::clicked, this, &FindBar::findNextRequested);

  _markAll = barButton(tr("&Mark All"), tr("Bookmark every matching line"), this);
  layout->addWidget(_markAll);
  connect(_markAll, &QPushButton::clicked, this, &FindBar::markAllRequested);

  // Stop and the progress field: Stop is the
  // one control enabled while a search runs; the field has no frame and nothing in it until
  // a search has run a second, then "42%" each second. Fixed width, so nothing moves.
  _stop = barButton(tr("&Stop"), tr("Stop the search (Esc)"), this);
  _stop->setEnabled(false);
  layout->addWidget(_stop);
  connect(_stop, &QPushButton::clicked, this, &FindBar::stopRequested);

  _close = barButton(tr("Close"), tr("Close (Esc)"), this);
  layout->addWidget(_close);
  connect(_close, &QPushButton::clicked, this, &FindBar::closeRequested);

  _progress = new QLabel{this};
  _progress->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  _progress->setFixedWidth(_progress->fontMetrics().horizontalAdvance(QStringLiteral("100% ")));
  layout->addWidget(_progress);
}

void FindBar::setRunning(bool running)
{
  for (QWidget* control : std::initializer_list<QWidget*>{_edit, _matchCase, _prev, _next, _markAll, _close})
  {
    control->setEnabled(!running);
  }
  _stop->setEnabled(running);
  if (!running)
  {
    setProgress({});
  }
}

void FindBar::setProgress(const QString& text)
{
  _progress->setText(text);
}

QString FindBar::query() const
{
  return _edit->text();
}

bool FindBar::caseSensitive() const
{
  return _matchCase->isChecked();
}

void FindBar::setSearch(const QString& query, bool caseSensitive)
{
  _edit->setText(query);
  _matchCase->setChecked(caseSensitive);
}

void FindBar::focusEdit()
{
  _edit->setFocus();
  _edit->selectAll();
}

void FindBar::keyPressEvent(QKeyEvent* event)
{
  if (event->key() == Qt::Key_Escape)
  {
    emit escapePressed();
    return;
  }
  QWidget::keyPressEvent(event);
}
