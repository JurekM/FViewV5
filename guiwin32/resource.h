// resource.h
// Resource ID definitions for FViewV5 GUI

#pragma once

// Menu IDs
#define IDR_MAINMENU                    100

// File menu
#define ID_FILE_OPEN                    1001
#define ID_FILE_EXIT                    1002
#define ID_FILE_CLOSE                   1004
#define ID_FILE_PRINT                   1005
#define ID_FILE_EXPORT                  1006
#define ID_FILE_PAGE_SETUP              1007
#define ID_FILE_STOP                    1008

// ExportDialog
#define IDD_EXPORT                      2500

#define IDC_EXPORT_PATH                 2600
#define IDC_EXPORT_BROWSE               2601
#define IDC_EXPORT_ENTIRE_FILE          2602
#define IDC_EXPORT_FROM_HERE            2603
#define IDC_EXPORT_SELECTION            2604
#define IDC_EXPORT_BOOKMARKS            2605

// Tools menu
#define ID_TOOLS_SETTINGS               1003

// View menu
// Zoom commands must be contiguous and must match the expectations of zoomFont()
// See also MainWindow::onCommand() and MainWindow::zoomFont()
#define ID_VIEW_ZOOM_IN                 1100
#define ID_VIEW_ZOOM_OUT                1101
#define ID_VIEW_ZOOM_RESET              1102

#define ID_VIEW_WRAP                    1103
#define ID_VIEW_REFRESH                 1104
#define ID_VIEW_GOTO                    1105
// Titles: captured from the selection, not authored. Show Titles governs the SCREEN;
// the Print tab's own checkbox governs the page. Two flags, one set of titles.
#define ID_VIEW_SHOW_TITLES             1106
#define ID_VIEW_CAPTURE_TITLES          1107
#define ID_VIEW_CLEAR_TITLES            1108
// A view toggle belongs in View, beside Show Titles,
// and like it has a Display-tab checkbox. Both save on the spot.
#define ID_VIEW_SHOW_GUTTER             1109

// Goto dialog
#define IDD_GOTO                        2700
#define IDC_GOTO_OFFSET                 2701
#define IDC_GOTO_FILESIZE               2702

// Edit menu
#define ID_EDIT_COPY                    1200
#define ID_EDIT_SELECT_ALL              1201
#define ID_EDIT_FIND                    1202
#define ID_EDIT_FIND_NEXT               1203
#define ID_EDIT_FIND_PREV               1204
#define ID_EDIT_FIND_CLOSE              1205
#define ID_EDIT_FIND_MARK_ALL           1206
#define ID_EDIT_FIND_STOP               1207
#define ID_EDIT_ERROR_NEXT              1208
#define ID_EDIT_ERROR_PREV              1209

// Format items (in View menu)
#define ID_FORMAT_BASE                  2000
#define ID_FORMAT_TEXT                  2001
#define ID_FORMAT_HEX                   2002
#define ID_FORMAT_STRINGS               2004

// MRU (Most Recently Used) file list
#define ID_MRU_BASE                     3001 // Base ID for MRU items; actual IDs are ID_MRU_BASE + index
#define ID_MRU_1                        3001
#define ID_MRU_2                        3002
#define ID_MRU_3                        3003
#define ID_MRU_4                        3004
#define ID_MRU_5                        3005
#define ID_MRU_6                        3006
#define ID_MRU_7                        3007
#define ID_MRU_8                        3008
#define ID_MRU_9                        3009
#define ID_MRU_LIMIT                    3010 // Exclusive upper bound for MRU IDs

// Help menu
#define ID_HELP_ABOUT                   1300
#define ID_HELP_OPEN_LOG                1302
#define ID_HELP_F1_HELP                 1303
#define ID_HELP_DETAILED_LOG            1304
#define ID_HELP_HEAL_FAULTS             1305 // Debug builds only; added at runtime

// About dialog
#define IDD_ABOUT                       2800
#define IDC_ABOUT_ICON                  2801
#define IDC_ABOUT_VERSION               2802
#define IDC_ABOUT_SETTINGS_PATH         2803
#define IDC_ABOUT_BOOKMARKS_PATH        2804
#define IDC_ABOUT_LOGFILE_PATH          2805
#define IDC_ABOUT_COLORS_PATH           2806

// FindBar dialog (child, docked at bottom of MainWindow)
#define IDD_FIND_BAR                    2900
#define IDC_FIND_EDIT                   2901
#define IDC_FIND_MATCH_CASE             2902
// 2903 is unused
#define IDC_FIND_MARK_ALL               2904
#define IDC_FIND_PREV                   2905
#define IDC_FIND_NEXT                   2906
#define IDC_FIND_CLOSE                  2907
#define IDC_FIND_STOP                   2908
#define IDC_FIND_PROGRESS               2909

// Bookmark menu
#define ID_BOOKMARK_TOGGLE              1400
#define ID_BOOKMARK_NEXT                1401
#define ID_BOOKMARK_PREV                1402
#define ID_BOOKMARK_CLEAR               1403
#define ID_BOOKMARK_SAVE                1404

// Accelerator table
#define IDR_ACCELERATORS                101

// Icon IDs
#define IDI_APP_ICON                    300

// Include settings dialog resources
#include "dialogs/SettingsDialogResource.h"

// Future resource IDs
// Dialog IDs start at 2000 (in SettingsDialogResource.h)
// String IDs will start at 400
