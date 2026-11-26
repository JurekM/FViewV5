// FindBar.h
// Find bar docked at the bottom of MainWindow — Qt counterpart of guiwin32/FindBar.
// Controls: find edit, "Match case" checkbox, status label, Prev / Next /
// Mark All / Close buttons. Hidden by default; Escape or Close hides it.

#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

class FindBar : public QWidget
{
  Q_OBJECT

public:
  explicit FindBar(QWidget* parent = nullptr);

  [[nodiscard]] QString query() const;
  [[nodiscard]] bool caseSensitive() const;

  void focusEdit();

  /// Fill the bar as the command line's --find and --match-case ask.
  void setSearch(const QString& query, bool caseSensitive);

  /// A search runs: Stop is the one control enabled. Not running: the reverse, and the
  /// progress field is emptied.
  void setRunning(bool running);

  /// The progress field's text: "42%", or empty.
  void setProgress(const QString& text);

signals:
  void findNextRequested();
  void findPrevRequested();
  void markAllRequested();
  void stopRequested();
  void closeRequested();
  /// Escape in the bar: MainWindow decides -- stop a running search, else close.
  void escapePressed();

protected:
  void keyPressEvent(QKeyEvent* event) override;

private:
  QLineEdit* _edit{nullptr};
  QCheckBox* _matchCase{nullptr};
  QPushButton* _prev{nullptr};
  QPushButton* _next{nullptr};
  QPushButton* _markAll{nullptr};
  QPushButton* _stop{nullptr};
  QPushButton* _close{nullptr};
  QLabel* _progress{nullptr};
};
