#pragma once

#include <windows.h>
#include <commdlg.h>

#include <StyleModel.h>

/// Font helpers the Settings tabs share. Each was written out twice, once per tab, and
/// each had to be changed twice when fonts began following the window's DPI -- the
/// argument for one copy. Every size goes through DpiScale for
/// the window the font is for -- except the font dialog's, which works at the session's
/// DPI (toChooseFontLogFont).

/// @brief The face for a colour patch: 9 pt Segoe UI -- the dialog's own font -- in the
///        element's bold and italic, at @p hwnd's current DPI. The caller deletes it.
/// @details 9 pt and CLEARTYPE_QUALITY: an 8 pt face at default quality reads thin once
///          Windows stops bitmap-stretching the dialog.
[[nodiscard]] HFONT makeSwatchFont(HWND hwnd, bool bold, bool italic);

/// @brief A FontSpec as the LOGFONT ChooseFontW opens on.
/// @details The height is at the SESSION's DPI (DpiScale::system), not the window's: the
///          font dialog works at the scale the session started with, so a window-DPI height
///          opens it on the wrong size after a scaling change. The one exception to "ask the window" in this GUI -- do not "fix" it.
///          The family is resolved (FontResolve.h), so the dialog opens on the face that is
///          actually used rather than on nothing when the stored family is empty.
[[nodiscard]] LOGFONTW toChooseFontLogFont(const fview::style::FontSpec& spec);

/// @brief The point size the user chose in ChooseFontW.
/// @details Read from CHOOSEFONTW::iPointSize (tenths of a point), which carries no DPI at
///          all -- so the returned size is right whatever scale the dialog assumed.
[[nodiscard]] float chosenPoints(const CHOOSEFONTW& cf);
