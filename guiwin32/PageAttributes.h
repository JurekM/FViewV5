// PageAttributes.h
#pragma once
#include <windows.h>

#include <optional>
#include <string>
#include <vector>

#include "Settings.h"

/// @file
/// @brief The session's page attributes — page size, orientation and paper tray — in the
///        shape the Windows common dialogs deal in: a DEVMODE inside an HGLOBAL.
/// @details Linux's counterpart is `MainWindow::ensureSessionPageLayout()` in `guilinux/`,
///          and the shape is deliberately the same: seed once per session from the three
///          stored fields, each validated against the printer actually attached, and fall
///          back to the driver's own default rather than applying a value this machine
///          cannot honour. Settings files are not portable documents, so what
///          is stored here is Windows' own vocabulary — a form name from this driver's
///          list, and a bin number in decimal — not a translation of Qt's.
///
///          The DEVMODE is kept rather than rebuilt from those three fields each time,
///          because it carries more than we can name: duplex, print quality and the
///          driver's own private tail all live in it, and a user who sets them through
///          Page Setup's Printer button should still have them when the print dialog
///          opens. The three named fields are what survives the session; the rest is what
///          the DEVMODE is for.

/// @brief Build a DEVMODE for the default printer, seeded from the stored page attributes.
/// @return A GlobalAlloc'd DEVMODE the caller owns, or nullptr when no printer answered.
/// @details nullptr is not an error worth showing anyone: it is exactly what every call
///          site here passed before this existed, and the dialogs read it as "open on the
///          driver's default".
[[nodiscard]] HGLOBAL createSeededDevMode(const fview::SheetLayout& page,
                                          const fview::PrinterSettings& printer);

/// @brief Build the DEVNAMES that names the default printer, its driver and its port.
/// @return A GlobalAlloc'd DEVNAMES the caller owns, or nullptr when no printer answered.
/// @details **A DEVMODE handed to a common dialog without one of these does not survive.**
///          The dialog has no printer to attach the DEVMODE to, so it initialises from the
///          current default printer's own stored settings instead -- our page size and
///          orientation are simply dropped, silently and with no error to catch. Page Setup
///          stores Legal landscape correctly and the print dialog opens on Letter portrait. The two handles travel together; every call site here passes both.
[[nodiscard]] HGLOBAL createSeededDevNames();

/// @brief Duplicate a DEVMODE handle, or return nullptr for a null one.
/// @details The common dialogs take ownership of the handle they are given and may
///          reallocate it, so a caller that wants to keep its own copy hands them a clone.
[[nodiscard]] HGLOBAL cloneDevMode(HGLOBAL source);

/// @brief Copy the page attributes out of @p hDevMode into the two places they live.
/// @details Two destinations rather than one because the tray changes nothing about the
///          printed page and the size and orientation change everything -- see
///          PrinterSettings in common/Settings.h.
/// @details A null handle, or a DEVMODE that declares none of the three fields, leaves the
///          stored values alone — a dialog that reports nothing has not told us to forget
///          what the user chose last time.
void readPageAttributes(HGLOBAL hDevMode, fview::SheetLayout& page,
                        fview::PrinterSettings& printer);

// ─── The parts that decide, separated from the parts that call Windows ─────────
//
// Everything below is pure: it takes the printer's own lists and the stored strings and
// says what to apply. That split is the only reason any of this can be tested — the
// degradation rules are where the bugs would be, and they need no printer to exercise.

/// @brief The paper id whose form name is exactly @p formName, or nullopt.
/// @details Exact match, like Linux's `QPageSize::key()` comparison. A name from another
///          machine that this driver does not offer simply misses, which is the graceful
///          degradation rather than a failure to report.
[[nodiscard]] std::optional<WORD> matchPaperId(const std::vector<std::wstring>& names,
                                               const std::vector<WORD>& ids,
                                               const std::wstring& formName);

/// @brief The form name for @p paperId, or an empty string when the printer has no such
///        paper.
[[nodiscard]] std::wstring paperNameFor(const std::vector<std::wstring>& names,
                                        const std::vector<WORD>& ids,
                                        WORD paperId);

/// @brief DMORIENT_PORTRAIT or DMORIENT_LANDSCAPE for "portrait" / "landscape".
/// @return nullopt for anything else, including an empty string and a capitalised
///         spelling — the stored vocabulary is exactly Linux's two lower-case words.
[[nodiscard]] std::optional<short> parseOrientation(const std::string& value);

/// @brief The word to store for a DEVMODE orientation.
/// @details Anything that is not landscape is portrait, matching the ternary Qt's side
///          stores through. This is the one field where both platforms' files agree, and
///          keeping them agreeing is worth more than distinguishing a value no DEVMODE
///          defines.
[[nodiscard]] std::string orientationName(short dmOrientation);

/// @brief The bin id @p value names, when this printer has it.
/// @details An empty @p bins means the driver reported no tray list at all, and the value
///          is then accepted unvalidated — the same position Linux is in permanently,
///          since `QPrinter::supportedPaperSources()` is Windows-only. Rejecting a tray we
///          have no evidence against would be worse than letting the spooler resolve it.
[[nodiscard]] std::optional<WORD> matchPaperSource(const std::vector<WORD>& bins,
                                                   const std::string& value);
