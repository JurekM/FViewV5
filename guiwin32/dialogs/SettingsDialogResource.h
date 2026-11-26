// SettingsDialogResource.h
// Resource IDs for settings dialog

#pragma once

// Dialog IDs
#define IDD_SETTINGS            2000
#define IDD_TAB_DISPLAY         2001
#define IDD_TAB_FORMATTING      2003   // kept from existing
#define IDD_TAB_PRINT           2005   // kept from existing
#define IDD_TAB_GENERAL         2006   // new

// Main dialog controls
#define IDC_TAB_CONTROL         2100

// Formatting tab controls (unchanged)
#define IDC_FORMATTER_COMBO     2400
#define IDC_FORMATTER_LABEL     2401
#define IDC_OPTIONS_LISTVIEW    2402

// ---------- Display tab (IDC_TDISPLAY_*) ----------
// Singles at 2800; the element grid's blocks at 2900+, spaced 10 apart so the model can
// grow past eight elements without renumbering. The grid deliberately sits clear of the
// singles: an earlier draft put ITALIC_BASE at 2840, and 2840+6 landed exactly on the
// line-spacing edit in the same dialog.
#define IDC_TDISPLAY_FONT_PILL         2800
#define IDC_TDISPLAY_CHOOSE_FONT       2801
#define IDC_TDISPLAY_PREVIEW           2802
#define IDC_TDISPLAY_LINE_SPACING      2803
#define IDC_TDISPLAY_LINE_SPACING_SPIN 2804
#define IDC_TDISPLAY_SHOW_HSCROLLBAR   2805
// The screen's title flag, pinned where the elements are edited. View > Show Titles is the
// other way to it and stays.
#define IDC_TDISPLAY_SHOW_TITLES       2806
// Beside Show titles for the same reason: the preview draws the gutter,
// so its switch sits with the preview. View > Show Gutter is the other way to it.
#define IDC_TDISPLAY_SHOW_GUTTER       2807
// The scheme picker and its Load button: the built-ins and the .colors files.
#define IDC_TDISPLAY_SCHEME            2808
#define IDC_TDISPLAY_LOAD_SCHEME       2809

// Element grid: one row per fview::style::ElementId, in DisplayTab.cpp's ROW_ORDER —
//   0 Text  1 CurrentLine  2 Bookmark  3 SearchMatch
//   4 SearchMatchActive  5 Title  6 Incomplete  7 Error
// Addressed as BASE + row, so no per-element ID is ever named in code and a new row needs
// only more .rc lines. The bounds checks derive from ELEMENT_COUNT, not from a last-element
// name, so they widen on their own.
#define IDC_TDISPLAY_LABEL_BASE        2900
#define IDC_TDISPLAY_FG_BASE           2910
#define IDC_TDISPLAY_BG_BASE           2920
#define IDC_TDISPLAY_BOLD_BASE         2930
#define IDC_TDISPLAY_ITALIC_BASE       2940

// ---------- Print tab (IDC_TPRINT_*) ----------
// Base 2850 — avoids collision with Export dialog (IDC_EXPORT_*=2600..2605)
#define IDC_TPRINT_HF_FONT_PILL         2850
#define IDC_TPRINT_HF_CHOOSE            2851
#define IDC_TPRINT_BODY_FONT_PILL       2852
#define IDC_TPRINT_BODY_CHOOSE          2853
#define IDC_TPRINT_PAGE_LAYOUT_PILL     2854
#define IDC_TPRINT_PAGE_SETUP           2855
#define IDC_TPRINT_SHOW_HEADER          2856
#define IDC_TPRINT_HEADER_TEXT          2857
#define IDC_TPRINT_HEADER_PLACEHOLDERS  2858
#define IDC_TPRINT_SHOW_FOOTER          2859
#define IDC_TPRINT_FOOTER_TEXT          2860
#define IDC_TPRINT_FOOTER_PLACEHOLDERS  2861
// Body element color swatches
#define IDC_TPRINT_COLOR_BODY           2870
#define IDC_TPRINT_COLOR_TITLE          2871
#define IDC_TPRINT_COLOR_ERROR          2872
#define IDC_TPRINT_COLOR_INCOMPLETE     2873
// Body element bold checkboxes (same order: body, title, error, incomplete)
#define IDC_TPRINT_BOLD_BODY            2874
#define IDC_TPRINT_BOLD_TITLE           2875
#define IDC_TPRINT_BOLD_ERROR           2876
#define IDC_TPRINT_BOLD_INCOMPLETE      2877
// Body element italic checkboxes
#define IDC_TPRINT_ITALIC_BODY          2878
#define IDC_TPRINT_ITALIC_TITLE         2879
// 2880 = IDC_TPRINT_PREVIEW — keep that
#define IDC_TPRINT_ITALIC_ERROR         2881
#define IDC_TPRINT_ITALIC_INCOMPLETE    2882
// Bookmark element color/bold/italic
#define IDC_TPRINT_COLOR_BOOKMARK                 2883
#define IDC_TPRINT_BOLD_BOOKMARK                  2884
#define IDC_TPRINT_ITALIC_BOOKMARK                2885
// Print preview
#define IDC_TPRINT_PREVIEW              2880
// Line spacing
#define IDC_TPRINT_LINE_SPACING         2887
#define IDC_TPRINT_LINE_SPACING_SPIN    2888
// Print test page. Sits beside Page Setup on the page-layout row: the two are one loop —
// change a margin, print, measure, adjust.
#define IDC_TPRINT_TEST_PAGE            2889
// Show titles on the printed page. The screen's own flag is View > Show Titles; these are
// two independent wishes over one set of titles, so they get two controls.
#define IDC_TPRINT_SHOW_TITLES          2890
// Faint outline around the print area. Off by default; a diagnostic aid, not decoration.
#define IDC_TPRINT_SHOW_PRINT_AREA      2891
// 2892 and 2893 are unused. Left unused rather than recycled: a
// stale value in someone's local build tree that suddenly names a live control is a worse
// bug than a gap in a numbering scheme with 8 spare values on either side of it.
// Header/footer as an element row. Its colour is a patch beside the other five, not
// ChooseFontW's CF_EFFECTS, and the font dialog no longer offers colour at all, so the
// value has exactly one editor. Bold and italic ARE shared with the font dialog — they are
// headerFont's own weight and italic, not an override — which is why they are only written
// on a click.
#define IDC_TPRINT_COLOR_HF             2895
#define IDC_TPRINT_BOLD_HF              2896
#define IDC_TPRINT_ITALIC_HF            2897

// ---------- General tab (IDC_TGEN_*) ----------
#define IDC_TGEN_DEFAULT_FORMATTER      2700
#define IDC_TGEN_AUTOWRAP               2701
// No gutter controls here: Show gutter moved to the Display tab beside its preview, and
// the width is computed from the font.
