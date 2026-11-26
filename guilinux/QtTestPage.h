// QtTestPage.h
// The print test page: one sheet that measures the page rather than showing content.
//
// It is not a QtPrintJob. There is no file to walk, no Manager, nothing to cancel and one
// page to emit, so it is a synchronous call on the GUI thread — the same free-function
// shape as showExportDialog() and showGotoDialog(). Borrowing the background-job
// scaffolding would add a thread to a call with nothing to wait for.
//
// Everything except the two boxes is painted by QtPrintEngine, exactly as QtPrintJob paints
// it. The one difference is deliberate and is the whole trick: the page is printed with
// setFullPage(true) and then translated by the print area's origin, after which every
// coordinate matches production. Outside that translate lies the region an ordinary page
// cannot address, which is where the driver-minimum box has to be drawn.

#pragma once

#include <vector>

#include <QPageLayout>
#include <QPrinter>

#include <Settings.h>  // common

class QWidget;

/// @brief Show the print dialog and print one test page. GUI thread only.
/// @param sessionLayout in/out — seeded from and updated with the user's page choices, the
///        same lifetime rule QtPrintJob::showDialogAndStart() follows, so the tune loop
///        stays on one printer.
/// @param sessionPaperSource in/out — as above.
/// @param page and @param appearance the settings to print WITH: the dialog's working copies, so the page
///        shows edits that have not been saved yet.
/// @returns false if the user cancelled or the painter could not start.
bool printTestPage(QWidget* parent, QPageLayout& sessionLayout,
                    QPrinter::PaperSource& sessionPaperSource,
                    const fview::SheetLayout& page,
                    const fview::style::Appearance::Page& appearance,
                    const std::vector<fview::Title>& titles);
