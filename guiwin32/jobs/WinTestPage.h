// WinTestPage.h
// The print test page — the instrument that answers "can I shrink my margins?" on real
// paper. The GDI counterpart of guilinux/QtTestPage.h; the page's entire CONTENT is
// platform-neutral and lives in common/PrintTestPage.h, so what is here is drawing only.

#pragma once

#include <vector>
#include <windows.h>

#include "Settings.h"

/// @brief Show the print dialog and, if the user confirms, print one test page.
/// @param owner    Dialog parent.
/// @param settings The print settings to measure — the caller's WORKING copy, not what is
///                 saved. The whole point is the tune loop (change a margin, print, look,
///                 adjust), and a page printed from the saved copy would ignore the edit
///                 that prompted it.
/// @param titles   Title lines, so the page shows the band at its real height.
/// @returns true if a page was sent to the printer; false on cancel or failure.
[[nodiscard]] bool printTestPage(HWND owner,
                                 const fview::SheetLayout& page,
                                 const fview::style::Appearance::Page& appearance,
                                 const fview::PrinterSettings& printer,
                                 const std::vector<fview::Title>& titles);
