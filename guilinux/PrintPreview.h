// PrintPreview.h — the Print tab's preview panel.
//
// Renders the canned document (common/StyleSample.h) through QtPrintEngine — the SAME
// engine QtPrintJob drives — so header and footer placeholder expansion, the separator
// rules, pickPrintStyle()'s error > incomplete > bookmark > body precedence and every
// colour come from the production path. There is no preview-specific painting code here
// to drift from what the printer does; this widget only decides where to put the paper.
//
// Its engine is built from the WIDGET, not from a QPrinter: the panel shows the page bands
// at readable size with the body truncated to what fits, rather than a whole sheet shrunk
// to a few hundred pixels. It therefore shows band structure and styling faithfully but
// NOT the page's proportions — true geometry is the print test page's job.
#pragma once

#include <QWidget>

#include <Settings.h>  // common

class PrintPreview : public QWidget
{
  Q_OBJECT

public:
  /// @param print the settings to preview; held by reference and re-read on every paint,
  ///        so the Print tab's in-place edits show up with nothing more than an update().
  PrintPreview(const fview::SheetLayout& page,
               const fview::style::Appearance::Page& ink,
               QWidget* parent = nullptr);

protected:
  void paintEvent(QPaintEvent* event) override;

private:
  const fview::SheetLayout& _page;
  const fview::style::Appearance::Page& _ink;
};
