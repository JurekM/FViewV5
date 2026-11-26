// Custom Windows messages for async communication between GUI components

#pragma once

#include <windows.h>

// DataProvider → ContentWindow: Data blocks available from backend
#define WM_USER_DATA_READY       (WM_USER + 601)

// DataProvider → ContentWindow: File opened successfully
#define WM_USER_FILE_OPENED      (WM_USER + 602)

// DataProvider → ContentWindow: Error occurred
#define WM_USER_ERROR            (WM_USER + 603)

// ContentWindow → MainWindow: Update status bar
#define WM_USER_UPDATE_STATUS    (WM_USER + 604)

// ExportJob → MainWindow: Export progress (wParam = lines written so far)
#define WM_USER_EXPORT_PROGRESS  (WM_USER + 605)

// ExportJob → MainWindow: Export finished (wParam = 1 success / 0 error or cancel)
#define WM_USER_EXPORT_DONE      (WM_USER + 606)

// PrintJob → MainWindow: Print progress (wParam=pagesRendered, lParam=totalPages; 0=unknown)
#define WM_USER_PRINT_PROGRESS   (WM_USER + 607)

// PrintJob → MainWindow: All pages rendered, EndDoc in progress (wParam=pagesRendered, lParam=0)
#define WM_USER_PRINT_FINALIZING (WM_USER + 608)

// PrintJob → MainWindow: Print finished (wParam = 1 success / 0 error or abort)
#define WM_USER_PRINT_DONE       (WM_USER + 609)

// ContentWindow → MainWindow: Bookmark state changed (toggle/clear/save)
#define WM_USER_BOOKMARK_CHANGED (WM_USER + 610)

// SearchWorker → ContentWindow: match found (lParam = heap-allocated FindOutcome*, handler deletes)
#define WM_USER_FIND_RESULT      (WM_USER + 611)

// SearchWorker → ContentWindow: no match found
#define WM_USER_FIND_NOT_FOUND   (WM_USER + 612)

// SearchWorker → ContentWindow: findAll complete (lParam = heap-allocated FindAllOutcome*, handler deletes)
#define WM_USER_FIND_ALL_RESULT  (WM_USER + 613)

// ContentWindow → MainWindow: a Find or Mark All finished; its outcome goes to the status bar.
// Its own message because WM_USER_UPDATE_STATUS fires on every scroll.
#define WM_USER_SEARCH_STATUS    (WM_USER + 614)

// SearchWorker → ContentWindow: how far a Find or Mark All has come (wParam = bytes done,
// lParam = bytes total); first after 1 s, then each 1 s
#define WM_USER_FIND_PROGRESS    (WM_USER + 615)

// ContentWindow → MainWindow: a search's progress changed; show getSearchProgress() in the Find bar
#define WM_USER_SEARCH_PROGRESS  (WM_USER + 616)

// SearchWorker → ContentWindow: the command line's start is resolved (lParam = heap-allocated
// StartOutcome*, handler deletes); the view opens there
#define WM_USER_START_RESOLVED   (WM_USER + 617)

// ContentWindow → MainWindow: short-lived status text ("Bookmark search wrapped"); lParam =
// heap-allocated std::wstring*, handler deletes. Qt's ContentView::transientStatus.
#define WM_USER_STATUS_MESSAGE   (WM_USER + 618)
