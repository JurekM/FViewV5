#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wil/com.h>
#include <filesystem>
#include <optional>
#include "rendering/VirtualScrollView.h"
#include "rendering/ContentRenderer.h"
#include "rendering/DisplayStyle.h"
#include "rendering/LineCache.h"
#include "DataProvider.h"
#include "rendering/SelectionController.h"
#include "WinBookmarkStore.h"
#include "ContentSearchController.h"
#include "WinMessageNotifier.h"

/// @brief Content window for text rendering and scrolling
/// @details Child window that handles Direct2D rendering, scrolling, and user interaction.
/// Owns its own DataProvider and LineCache — fully self-contained data pipeline.
class ContentWindow
{
public:
  ContentWindow() = default;
  ~ContentWindow() = default;

  /// @brief Create the content window as a child
  /// @param hInstance Application instance
  /// @param hwndParent Parent window handle
  /// @param x Left position
  /// @param y Top position
  /// @param width Window width
  /// @param height Window height
  /// @return true on success
  bool create(HINSTANCE hInstance, HWND hwndParent,
              int x, int y, int width, int height,
              const std::filesystem::path& bookmarkPath);

  /// @brief Get window handle
  [[nodiscard]] HWND getHwnd() const
  {
    return _hwnd;
  }

  /// @brief Get scroll view (for status bar updates, etc.)
  [[nodiscard]] VirtualScrollView& getScrollView()
  {
    return _scrollView;
  }

  /// @brief Get display style (for settings application)
  [[nodiscard]] DisplayStyle& getDisplayStyle()
  {
    return _displayStyle;
  }

  /// @brief Request repaint
  void invalidate();

  /// @brief Handle keyboard navigation (called by MainWindow WM_KEYDOWN)
  bool handleKeyDown(WPARAM wParam, LPARAM lParam);

  /// @brief Open a file (replaces MainWindow calling _dataProvider directly)
  void openFile(const std::wstring& filePath, size_t initialLines);

  /// @brief Close current file and return to empty state
  void closeFile();

  /// @brief Set formatter name and options
  void setFormatter(const std::string& name, const fview::FormatterOptions& options);

  /// @brief Refresh formatted data at current position (clear cache, re-request)
  /// @param bytes Optional byte limit for the request (0 = use lines only).
  ///   Pass a non-zero value and lines=0 to request a fixed byte window (e.g. on
  ///   formatter switch) so that topOffset falls within a fully-formed line in the
  ///   new formatter even when switching from a fixed-width formatter like hex.
  void refreshData(uint64_t position, size_t lines, size_t bytes = 0);

  /// @brief Get file metadata (for MainWindow status bar and title updates)
  [[nodiscard]] DataProvider::FileMetadata getFileMetadata() const;

  /// @brief Get last error message from data provider
  [[nodiscard]] std::wstring getLastError() const;

  /// @brief Jump to the given file byte offset (mirrors scrollbar thumb-release behaviour)
  void gotoOffset(uint64_t offset);

  /// @brief Open the next file at the command line's start -- --line or --position, then
  ///        --find, then --before -- resolved once it has opened.
  void setStartRequest(const fview::ExportRange& range);

  // Bookmark operations
  void bookmarkToggle();
  void bookmarkNext();
  void bookmarkPrev();
  void bookmarkClear();
  void bookmarkToggleSave();

  // Edit > Next Error / Previous Error: over the error lines in the cache only, never
  // causing a read.
  void errorNext();
  void errorPrev();
  [[nodiscard]] bool hasErrorLines() const;
  [[nodiscard]] bool isBookmarkPersistenceEnabled() const;
  [[nodiscard]] size_t getBookmarkCount() const;
  [[nodiscard]] const fview::Bookmarks& getBookmarks() const;

  /// @brief Get selection as a file byte range for export.
  /// @return {startOffset, byteCount}; both 0 when there is no active selection.
  [[nodiscard]] std::pair<uint64_t, uint64_t> getSelectionByteRange() const;

  /// @brief Copy current selection to clipboard as plain text (CF_UNICODETEXT)
  void copyToClipboard();

  /// @brief The committed selection as UTF-8, empty when nothing is selected.
  /// @details Used by View > Save Selection as Titles. UTF-8 because that is what
  ///          fview::Title holds; the view's own copy is UTF-16.
  [[nodiscard]] std::string getSelectionText() const;

  /// @brief Pin these lines above the scrolling body (or stop pinning them).
  void setTitles(const std::vector<fview::Title>& titles, bool show);

  /// @brief Select all text visible in the line cache
  void selectAll();

  /// @brief Start async search forward from after the current active match (or top of viewport)
  void searchFindNext(const std::wstring& query, bool caseSensitive);

  /// @brief Start async search backward from before the current active match (or top of viewport)
  void searchFindPrev(const std::wstring& query, bool caseSensitive);

  /// @brief Cancel search and clear highlights
  void searchCancel();

  /// @brief Scan the entire file for all occurrences of query and bookmark each matching line
  /// not already marked. It only adds.
  void searchBookmarkAll(const std::wstring& query, bool caseSensitive);

  /// @brief Stop the search in flight, keeping the query and the highlighted match
  void searchStop();

  /// @brief Whether a Find or Mark All is in flight
  [[nodiscard]] bool isSearchRunning() const;

  /// @brief The Find bar's progress field: "42%" once a search has run a second, else ""
  [[nodiscard]] std::wstring getSearchProgress() const;

  /// @brief Show or hide the horizontal scrollbar (scroll position unaffected)
  void setShowHorizontalScrollBar(bool show);

  /// @brief Status text for the FindBar status label
  /// @return "Found" / "Not found" / ""
  [[nodiscard]] std::wstring getSearchStatus() const;

private:
  void errorNavigate(bool forward);

  // Window procedure (static)
  static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

  // Instance window procedure
  LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

  // Message handlers
  void onCreate();
  void onDestroy();
  void onPaint();
  void onSize(int width, int height);
  bool onVerticalScroll(WPARAM wParam, LPARAM lParam);
  bool onHorizontalScroll(WPARAM wParam, LPARAM lParam);
  void onMouseWheel(WPARAM wParam, LPARAM lParam);
  void onMouseHWheel(WPARAM wParam, LPARAM lParam);
  void onLButtonDown(int x, int y, WPARAM wParam);
  void onMouseMove(int x, int y);
  void onLButtonUp();
  void onLButtonDblClk(int x, int y);

  /// @brief Apply the Win32 side effects requested by a SelectionController call
  void applySelectionEffects(const SelectionController::Effects& effects);

  // Data pipeline handlers
  void onDataReady();
  void onFileOpened();
  void requestData(const VirtualScrollView::MoreDataRequest& more);

  // Rendering
  void render();

  // Scrolling helpers
  void verticalScroll(VirtualScrollView::VScrollAction action, int count, uint64_t offset);
  void horizontalScroll(VirtualScrollView::HScrollAction action, int count = 1);
  void scrollMatchIntoView(const fview::SearchMatch& match);

  // Helpers
  // Short-lived status text, shown in MainWindow's message part.
  void setStatusMessage(const std::wstring& message);

  HWND _hwnd{nullptr};
  HWND _hwndParent{nullptr};
  HINSTANCE _hInstance{nullptr};

  // Line cache (owned by ContentWindow)
  LineCache _lineCache{};

  // Virtual scroll view (file content display)
  VirtualScrollView _scrollView{_lineCache};

  // Data provider (owned by ContentWindow)
  DataProvider _dataProvider{};

  // Current file path
  std::wstring _currentFilePath{};

  // Bookmark store (Win32 exclusive-lock implementation)
  WinBookmarkStore _bookmarkStore{};
  std::filesystem::path _bookmarksFilePath{};

  // Direct2D/DirectWrite device resources and draw pass (rendering/ContentRenderer.h)
  ContentRenderer _renderer{};

  // Display style (owns all presentation resources)
  DisplayStyle _displayStyle{};

  // Selection drag/click state machine (rendering/SelectionController.h)
  SelectionController _selection{};

  // Scroll settings
  int _scrollLines{3};
  bool _showHScrollBar{true};

  // Formatter state (mirrored from DataProvider for search use)
  std::string _currentFormatterName{"text"};
  fview::FormatterOptions _currentFormatterOptions{};

  // Worker → GUI notification adapter (targets this window; set in onCreate)
  WinMessageNotifier         _notifier{};

  // Search state machine (query, active match, wrap arming, highlight building)
  ContentSearchController    _search{};
  std::optional<fview::ExportRange> _pendingStart{};  // setStartRequest(), until the file opens
  std::optional<uint64_t>    _currentLineOffset{};    // "you are here": set by click and by find result

  // Window class name
  static constexpr wchar_t CLASS_NAME[] = L"FViewV5ContentWindow";
};
