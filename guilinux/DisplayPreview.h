// DisplayPreview.h
// The Display tab's live preview. It renders the canned sample document by calling
// renderLines() — the LIVE VIEW'S renderer, not a copy of it — so a change to how a
// bookmarked or matched line looks reaches the preview and the window together, or reaches
// neither. Anything that paints a line without going through that function is a second
// implementation and will drift.
#pragma once

#include <QWidget>

#include <Settings.h>  // common

class DisplayPreview : public QWidget
{
  Q_OBJECT

public:
  /// @param working the settings this panel previews; read on every repaint, so the caller
  ///        edits them in place and calls refresh().
  explicit DisplayPreview(const fview::Settings& working, QWidget* parent = nullptr);

  /// Re-read the settings and repaint. Every Display-tab edit funnels here.
  void refresh();

protected:
  void paintEvent(QPaintEvent* event) override;

private:
  const fview::Settings& _working;
};
