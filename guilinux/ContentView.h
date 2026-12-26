// ContentView.h
// The Qt display mediator — owns the shared display core (LineCacheT<char>,
// ScrollModelT<char>, DataProviderT<char>) plus the Qt paint/scroll layer.
// Port of guiwin32/ContentWindow's onFileOpened/onDataReady/requestData
// orchestration (accepted duplication; that file is the reference).

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include <QWidget>

#include <DataProviderT.h>
#include <LineCache.h>
#include <ScrollModel.h>
#include <SelectionController.h>
#include <Settings.h>
#include <StdBookmarkStore.h>

#include "DisplayStyleQt.h"
#include "LineRenderer.h"
#include "QtNotifier.h"
#include "SearchController.h"

class QScrollBar;

class ContentView : public QWidget
{
  Q_OBJECT

public:
  explicit ContentView(QWidget* parent = nullptr);
  ~ContentView() override;

  void applySettings(const fview::Settings& settings);
  /// @brief Show or hide the offset gutter in the renderer.
  /// @details Touches only this view's LayoutConfig. MainWindow owns the authoritative
  ///          Settings::layout.showGutter and must update it too — applySettings() rebuilds
  ///          LayoutConfig from there and would otherwise revert this.
  void setShowGutter(bool show);
  void openFile(const std::string& filePath, size_t initialLines);
  void closeFile();

  /// Forwarded to the DataProvider; empty name = options-only update.
  void setFormatter(const std::string& name, const fview::FormatterOptions& options);

  /// Jump to a byte offset (mirrors the scrollbar thumb-release behaviour).
  void gotoOffset(uint64_t offset);

  /// Open the next file at the command line's start -- --line or --position, then --find,
  /// then --before -- resolved once it has opened.
  void setStartRequest(const fview::ExportRange& range)
  {
    _pendingStart = range;
  }

  /// Clear the cache and re-request at the given position (formatter change).
  void refreshData(uint64_t position, size_t lines, size_t bytes = 0);

  [[nodiscard]] fview::DataProviderT<char>::FileMetadata getFileMetadata() const;
  [[nodiscard]] std::string getLastError() const;
  [[nodiscard]] const fview::RenderInfo& getRenderInfo() const;
  [[nodiscard]] bool hasFile() const
  {
    return !_currentFilePath.empty();
  }

  [[nodiscard]] size_t getBookmarkCount() const;

  /// Snapshot for a print job — Bookmarks is copy-safe, which is how
  /// PrintConfiguration already carries it across to the Win32 worker.
  // NOLINTNEXTLINE(cppcoreguidelines-slicing): the marks only, leaving the store's file behind
  [[nodiscard]] fview::Bookmarks getBookmarksSnapshot() const { return _bookmarkStore; }

  void bookmarkToggle();
  void bookmarkNext();
  void bookmarkPrev();

  // Edit > Next Error / Previous Error: over the error lines in the cache only, never
  // causing a read.
  void errorNext();
  void errorPrev();
  [[nodiscard]] bool hasErrorLines() const { return _lineCache.hasErrorLines(); }
  void bookmarkClear();
  /// Turn bookmark auto-save on or off; off erases this file's stored entry
  void bookmarkToggleSave();
  [[nodiscard]] bool isBookmarkPersistenceEnabled() const;

  void searchFindNext(const QString& query, bool caseSensitive);
  void searchFindPrev(const QString& query, bool caseSensitive);
  void searchBookmarkAll(const QString& query, bool caseSensitive);
  void searchCancel();
  /// Stop the search in flight, keeping the query and the highlighted match.
  void searchStop();
  [[nodiscard]] bool isSearchRunning() const;
  /// The Find bar's progress field: "42%" once a search has run a second, else "".
  [[nodiscard]] QString getSearchProgress() const;
  [[nodiscard]] QString getSearchStatus() const;

  /// Zoom the content font; returns true when the size changed (repaints).
  bool zoomIn();
  bool zoomOut();
  bool zoomReset();
  [[nodiscard]] double fontPointSize() const
  {
    return _style.font().pointSizeF();
  }

  void copyToClipboard();
  /// @brief The selected text, newline-separated, or empty when nothing is selected.
  /// @details Shared with copyToClipboard() so the clipboard and View > Save Selection as
  ///          Titles can never disagree about what "the selection" is.
  [[nodiscard]] std::string selectionText() const;

  /// @brief Titles pinned above the scrolling body, and whether to show them.
  /// @details The same titles that print above the body on every page — one concept, two
  ///          renderings. Copied in rather than read from Settings on each paint, so the
  ///          paint path touches no settings object.
  void setTitles(const std::vector<fview::Title>& titles, bool show);
  void selectAll();

  /// Selection as {startOffset, byteCount} for export; both 0 if none.
  [[nodiscard]] std::pair<uint64_t, uint64_t> getSelectionByteRange() const;

signals:
  void fileOpened();        // metadata ready — parent updates title/status
  void errorOccurred();     // parent fetches getLastError() and reports
  void statusChanged();     // scroll position changed — parent updates status bar
  void zoomRequested(int steps);  // Ctrl+wheel; positive = zoom in
  void transientStatus(const QString& message);  // short-lived status bar text
  void searchStatusChanged();  // FindBar status label needs a refresh
  void searchProgressChanged();  // a FindProgress notice: the Find bar's percentage
  void escapePressed();        // Esc with nothing to clear locally — parent may close FindBar
  void findAgainRequested(bool backwards);  // Return/Shift+Return — parent finds if the bar is open

protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;

private slots:
  /// GUI-thread dispatch for QtNotifier events (queued connection)
  void onNotified(int event, quint64 first, quint64 second, void* payload);
  void onVScrollAction(int action);
  void onVScrollReleased();
  void onHScrollAction(int action);
  void onHScrollMoved(int position);

private:
  /// @brief Height the pinned title band occupies, 0 when there is none.
  /// @details Subtracted from the body's line budget AND added to where the body's walk
  ///          starts. Doing both with one quantity is what keeps them in step — see the
  ///          linesVisible comment in paintEvent() for what happens when they disagree.
  [[nodiscard]] float titleBandHeight(float lineHeight) const;
  void paintTitleBand(QPainter& painter, float lineHeight, float textLeft,
                      float viewportWidth, float topMargin) const;

  void onFileOpened();
  void onDataReady();
  void onFindResult(fview::FindOutcome* heapOutcome);
  void onStartResolved(fview::StartOutcome* heapOutcome);
  void onFindAllResult(fview::FindAllOutcome* heapOutcome);
  void scrollMatchIntoView(const fview::SearchMatch& match);
  /// Deferral policy plus applyScroll(). Every caller that represents a user action
  /// goes through here; the deferred-jump release in onDataReady() deliberately does
  /// not, because it has already been through the policy once.
  void verticalScroll(fview::VScrollAction action, int count, uint64_t offset);
  void errorNavigate(bool forward);
  /// Move the model and fetch what the move needs — no deferral, no re-arming.
  /// Split out of verticalScroll() so releasing a deferred jump cannot re-enter the
  /// policy that armed it; see the release sites in onDataReady().
  void applyScroll(fview::VScrollAction action, int count, uint64_t offset);
  void horizontalScroll(fview::HScrollAction action, int count);

  /// Smart repaint: cache hit → update() immediately; miss → async fetch,
  /// repaint arrives with the DataReady notification.
  void requestData(const fview::MoreDataRequest& more, bool repaintOnCacheHit = true);
  /// Forget any deferred jump. One place, so a new kind of pending move cannot be
  /// left behind by one of the several callers that must cancel them all.
  void clearPendingJumps();
  void updateVerticalScrollBar();
  void updateHorizontalScrollBar();
  void layoutScrollBars();

  /// Apply the platform side effects a SelectionController call asks for.
  /// capture/release are no-ops: Qt auto-grabs the mouse between press and
  /// release on the pressed widget.
  void applySelectionEffects(const fview::SelectionControllerT<char>::Effects& effects);
  [[nodiscard]] fview::SelectionPoint hitTestEvent(
    const QMouseEvent* event, fview::BelowText belowText = fview::BelowText::Invalid) const;

  [[nodiscard]] int viewportWidth() const;
  [[nodiscard]] int viewportHeight() const;
  /// @brief Band the horizontal scroll bar occupies; 0 when it is turned off
  [[nodiscard]] int horizontalBarHeight() const;

  // Member order is load-bearing: destruction runs in reverse, so the data
  // provider (worker thread holding the notifier pointer) is destroyed before
  // the notifier, and the model (holding a cache reference) before the cache.
  fview::LineCacheT<char> _lineCache{};
  fview::ScrollModelT<char> _model{_lineCache};
  QtNotifier _notifier{};
  fview::DataProviderT<char> _dataProvider{[](const fview::FormattedBlockPtr& block) { return block; }};
  fview::StdBookmarkStore _bookmarkStore{};
  std::vector<std::string> _titles{};
  bool _showTitles{false};
  fview::SelectionControllerT<char> _selection{};
  // Declared after _notifier: the owned SearchWorker holds the notifier
  // pointer across threads, so it must be destroyed (joining its thread)
  // before the notifier goes away.
  SearchController _search{};
  DisplayStyleQt _style{};

  QScrollBar* _vScrollBar{nullptr};
  QScrollBar* _hScrollBar{nullptr};
  bool _showHScrollBar{true};  // layout.showHorizontalScrollBar

  std::string _currentFilePath{};
  std::string _currentFormatterName{"text"};
  fview::FormatterOptions _currentFormatterOptions{};
  std::filesystem::path _bookmarksFilePath{};
  std::optional<fview::ExportRange> _pendingStart{};  // setStartRequest(), until the file opens
  std::optional<uint64_t> _currentLineOffset{};
  int _wheelScrollLines{3};
  uint64_t _vScrollScale{1};
  // True between openFile() and the FileOpened notification. Qt repaints
  // eagerly in that window (unlike Win32), and a paint against the still-empty
  // cache would request the viewport again — duplicating the initial request
  // the open already carries.
  bool _fileOpenPending{false};
  // Deferred positional jump: when a Position scroll targets a region not in
  // cache, the view stays where it is (no blank frame) while the target is
  // fetched; onDataReady() applies the jump once the data arrives. See
  // verticalScroll().
  std::optional<uint64_t> _pendingJumpOffset{};
  /// Ctrl+End waiting for the file's tail; the Bottom analogue of _pendingJumpOffset,
  /// a flag rather than an offset because the last page's top is not known until the
  /// lines are cached.
  bool _pendingBottom{false};
};
