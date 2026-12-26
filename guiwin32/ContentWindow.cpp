#include "ContentWindow.h"
#include "DpiScale.h"
#include "messages.h"
#include "Helpers.h"
#include "StatusBarText.h"
#include "resource.h"
#include "Utilities.h"
#include <windowsx.h>
#include <shlobj.h>
#include <wil/result.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cwctype>

#if defined(min)
#undef min
#endif
#if defined(max)
#undef max
#endif

// Create the content window
bool ContentWindow::create(HINSTANCE hInstance, HWND hwndParent,
                           int x, int y, int width, int height,
                           const std::filesystem::path& bookmarkPath)
{
  _hInstance = hInstance;
  _hwndParent = hwndParent;
  _bookmarksFilePath = bookmarkPath;

  // Register window class
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(WNDCLASSEXW);
  wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
  wc.lpfnWndProc = ContentWindow::windowProc;
  wc.hInstance = hInstance;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = nullptr;  // We paint everything
  wc.lpszClassName = CLASS_NAME;

  if (!RegisterClassExW(&wc))
  {
    DWORD error{GetLastError()};
    if (error != ERROR_CLASS_ALREADY_EXISTS)
    {
      SPDLOG_ERROR("RegisterClassExW: {}", error);
      return false;
    }
  }

  // Initialize Direct2D before creating window
  if (!_renderer.initialize())
  {
    SPDLOG_ERROR("ContentRenderer::initialize failed");
    return false;
  }

  // Create child window
  _hwnd = CreateWindowExW(
    0,
    CLASS_NAME,
    nullptr,
    WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL,
    x, y, width, height,
    hwndParent,
    nullptr,
    hInstance,
    this  // User data (this pointer)
  );

  if (!_hwnd)
  {
    SPDLOG_ERROR("CreateWindowExW: {}", GetLastError());
    return false;
  }

  return true;
}

// Static window procedure
LRESULT CALLBACK ContentWindow::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
  ContentWindow* pThis{nullptr};

  if (msg == WM_NCCREATE)
  {
    const CREATESTRUCT* pCreate{reinterpret_cast<CREATESTRUCT*>(lParam)};
    pThis = static_cast<ContentWindow*>(pCreate->lpCreateParams);
    SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    pThis->_hwnd = hwnd;
  }
  else
  {
    pThis = reinterpret_cast<ContentWindow*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
  }

  if (pThis)
  {
    return pThis->handleMessage(msg, wParam, lParam);
  }

  return DefWindowProc(hwnd, msg, wParam, lParam);
}

// Instance message handler
LRESULT ContentWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
  SPDLOG_TRACE("MESSAGE: msg={}, wParam={}, lParam={}",
              fview::windowsMessageName(msg),
              static_cast<int64_t>(wParam),
              static_cast<int64_t>(lParam));

  switch (msg)
  {
  case WM_CREATE:
    onCreate();
    return 0;

  case WM_DESTROY:
    onDestroy();
    return 0;

  case WM_PAINT:
    onPaint();
    return 0;

  case WM_SIZE:
  {
    const int width{LOWORD(lParam)};
    const int height{HIWORD(lParam)};
    onSize(width, height);
    return 0;
  }

  case WM_VSCROLL:
    if (onVerticalScroll(wParam, lParam))
    {
      return 0;
    }
    break;

  case WM_HSCROLL:
    if (onHorizontalScroll(wParam, lParam))
    {
      return 0;
    }
    break;

  case WM_MOUSEWHEEL:
    onMouseWheel(wParam, lParam);
    return 0;

  case WM_MOUSEHWHEEL:
    onMouseHWheel(wParam, lParam);
    return 0;

  case WM_LBUTTONDOWN:
    onLButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), wParam);
    return 0;

  case WM_MOUSEMOVE:
    onMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
    return 0;

  case WM_LBUTTONUP:
    onLButtonUp();
    return 0;

  case WM_LBUTTONDBLCLK:
    onLButtonDblClk(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
    return 0;

  case WM_KEYDOWN:
    if (handleKeyDown(wParam, lParam))
    {
      return 0;
    }
    break;

  case WM_USER_FILE_OPENED:
    onFileOpened();
    return 0;

  case WM_USER_DATA_READY:
    onDataReady();
    return 0;

  case WM_USER_ERROR:
    // Forward error to parent for display
    PostMessage(_hwndParent, WM_USER_ERROR, 0, 0);
    return 0;

  case WM_USER_FIND_RESULT:
  {
    if (auto match{_search.onFindResult(reinterpret_cast<fview::FindOutcome*>(lParam))}; match)
    {
      _currentLineOffset = match->lineOffset;
      const auto& renderInfo{_scrollView.getRenderInfo()};
      const bool lineVisible{renderInfo.topOffset <= match->lineOffset &&
                       match->lineOffset <= renderInfo.bottomOffset};
      if (!lineVisible)
      {
        gotoOffset(match->lineOffset);
      }
      scrollMatchIntoView(*match);
      InvalidateRect(_hwnd, nullptr, FALSE);
    }
    PostMessage(_hwndParent, WM_USER_UPDATE_STATUS, 0, 0);
    PostMessage(_hwndParent, WM_USER_SEARCH_STATUS, 0, 0);
    return 0;
  }

  case WM_USER_START_RESOLVED:
  {
    if (auto outcome{_search.onStartResolved(reinterpret_cast<fview::StartOutcome*>(lParam))}; outcome)
    {
      gotoOffset(outcome->start);
      if (outcome->match)
      {
        _currentLineOffset = outcome->match->lineOffset;
        scrollMatchIntoView(*outcome->match);
      }
      else if (outcome->findAsked || !outcome->pastEnd.empty())
      {
        MessageBeep(MB_ICONASTERISK);  // as a Find that finds nothing
      }
      InvalidateRect(_hwnd, nullptr, FALSE);
      PostMessage(_hwndParent, WM_USER_UPDATE_STATUS, 0, 0);
    }
    PostMessage(_hwndParent, WM_USER_SEARCH_STATUS, 0, 0);
    return 0;
  }

  case WM_USER_FIND_NOT_FOUND:
    _search.onNotFound(reinterpret_cast<fview::FindOutcome*>(lParam));   // next find wraps from the opposite edge
    MessageBeep(MB_ICONASTERISK);
    PostMessage(_hwndParent, WM_USER_SEARCH_STATUS, 0, 0);
    return 0;

  case WM_USER_FIND_PROGRESS:
    _search.onFindProgress(static_cast<uint64_t>(wParam), static_cast<uint64_t>(lParam));
    PostMessage(_hwndParent, WM_USER_SEARCH_PROGRESS, 0, 0);
    return 0;

  case WM_USER_FIND_ALL_RESULT:
  {
    // The controller takes ownership and adds the bookmarks: Mark All only adds.
    (void)_search.onFindAllResult(reinterpret_cast<fview::FindAllOutcome*>(lParam), _bookmarkStore);
    PostMessage(_hwndParent, WM_USER_BOOKMARK_CHANGED, 0, 0);
    PostMessage(_hwndParent, WM_USER_SEARCH_STATUS, 0, 0);
    InvalidateRect(_hwnd, nullptr, FALSE);
    return 0;
  }
  }

  return DefWindowProc(_hwnd, msg, wParam, lParam);
}

void ContentWindow::onCreate()
{
  // Worker notifications (search, data) target this window
  _notifier.setTarget(_hwnd);

  // DataProvider notifies this window directly
  _dataProvider.setNotifyWindow(_hwnd);

  _scrollView.initialize(_hwnd);

  _lineCache.setMaxBytes(fview::DISPLAY_CACHE_BYTES);

  // Get mouse wheel scroll setting
  if (!SystemParametersInfo(SPI_GETWHEELSCROLLLINES, 0, &_scrollLines, 0))
  {
    _scrollLines = 3;
  }

  _renderer.setWindow(_hwnd);
  _renderer.createDeviceResources(_displayStyle);

  // Get initial size
  RECT rect;
  GetClientRect(_hwnd, &rect);
  onSize(rect.right - rect.left, rect.bottom - rect.top);
}

void ContentWindow::onDestroy()
{
  _dataProvider.shutdown();
  _scrollView.cleanup();
}

void ContentWindow::onPaint()
{
  PAINTSTRUCT ps;
  BeginPaint(_hwnd, &ps);
  render();
  EndPaint(_hwnd, &ps);
}

void ContentWindow::onSize(int width, int height)
{
  // The Win32 boundary: pixels in, DIPs out. The HWND render
  // target is sized in pixels; the view measures in DIPs, like the DirectWrite metrics
  // it divides the size by.
  _renderer.resize(width, height);
  const DpiScale scale{DpiScale::of(_hwnd)};
  _scrollView.resize(scale.dips(width), scale.dips(height));
}

void ContentWindow::render()
{
  // Build match highlights for visible lines when a search is active
  auto highlights{_search.makeHighlights(_lineCache)};

  _scrollView.setCurrentLine(_currentLineOffset.value_or(UINT64_MAX));
  auto result{_renderer.render(_scrollView, _displayStyle, _selection.state(),
                               _bookmarkStore, highlights)};

  if (result.deviceLost)
  {
    InvalidateRect(_hwnd, nullptr, FALSE);
  }

  // If render needs more data, request it directly (no WM_USER_REQUEST_DATA roundtrip)
  if (result.rendered && result.more.incompleteRender && (result.more.lines || result.more.bytes))
  {
    requestData(result.more);
  }
}

void ContentWindow::verticalScroll(VirtualScrollView::VScrollAction action, int count, uint64_t offset)
{
  _lineCache.openBatch();
  auto more{_scrollView.verticalScroll(action, count, offset)};
  requestData(more);
  PostMessage(_hwndParent, WM_USER_UPDATE_STATUS, 0, 0);
}

void ContentWindow::horizontalScroll(VirtualScrollView::HScrollAction action, int count)
{
  _scrollView.horizontalScroll(action, count);
  InvalidateRect(_hwnd, nullptr, FALSE);
}

void ContentWindow::scrollMatchIntoView(const fview::SearchMatch& match)
{
  const auto& renderInfo{_scrollView.getRenderInfo()};
  if (0 == renderInfo.visibleColumns)
  {
    return;
  }

  constexpr size_t CONTEXT{4};
  const size_t wStart{match.wcharStart};
  const size_t wEnd{wStart + match.wcharLength};
  const size_t hOff{renderInfo.horizontalOffset};
  const size_t visible{renderInfo.visibleColumns};

  if (hOff <= wStart && wEnd <= hOff + visible)
  {
    return;  // already fully visible
  }

  size_t newOff;
  if (wStart < hOff || visible <= match.wcharLength)
  {
    // Off-left or wider than viewport: show start with left context
    newOff = CONTEXT <= wStart ? wStart - CONTEXT : 0;
  }
  else
  {
    // Off-right: scroll so match end sits CONTEXT chars from the right edge
    const size_t ideal{wEnd + CONTEXT};
    newOff = visible < ideal ? ideal - visible : 0;
  }

  horizontalScroll(VirtualScrollView::HScrollAction::ThumbPosition, static_cast<int>(newOff));
}

bool ContentWindow::onVerticalScroll(WPARAM wParam, LPARAM /*lParam*/)
{
  SPDLOG_TRACE("ContentWindow: WM_VSCROLL");

  const int action{LOWORD(wParam)};

  switch (action)
  {
  case SB_LINEUP:
    verticalScroll(VirtualScrollView::VScrollAction::LineUp, 1, 0);
    return true;

  case SB_LINEDOWN:
    verticalScroll(VirtualScrollView::VScrollAction::LineDown, 1, 0);
    return true;

  case SB_PAGEUP:
    verticalScroll(VirtualScrollView::VScrollAction::PageUp, 0, 0);
    return true;

  case SB_PAGEDOWN:
    verticalScroll(VirtualScrollView::VScrollAction::PageDown, 0, 0);
    return true;

  case SB_TOP:
    verticalScroll(VirtualScrollView::VScrollAction::Top, 0, 0);
    return true;

  case SB_BOTTOM:
    verticalScroll(VirtualScrollView::VScrollAction::Bottom, 0, 0);
    return true;

  case SB_THUMBTRACK:
    // Intentionally ignored: do not scroll, too expensive, act only on SB_THUMBPOSITION (mouse button release)
    // There is a proposed solution with a position display rather than scrolling.
    return true;

  case SB_THUMBPOSITION:
  {
    SCROLLINFO si{};
    si.cbSize = sizeof(SCROLLINFO);
    si.fMask = SIF_TRACKPOS;
    if (GetScrollInfo(_hwnd, SB_VERT, &si))
    {
      uint64_t offset{static_cast<uint64_t>(si.nTrackPos)};
      SPDLOG_INFO("Jump: scroll bar to offset {}", offset);
      verticalScroll(VirtualScrollView::VScrollAction::Position, 0, offset);
    }
    return true;
  }
  }

  return false;
}

bool ContentWindow::onHorizontalScroll(WPARAM wParam, LPARAM /*lParam*/)
{
  const int action{LOWORD(wParam)};

  switch (action)
  {
  case SB_LINELEFT:
    horizontalScroll(VirtualScrollView::HScrollAction::Left, 1);
    return true;

  case SB_LINERIGHT:
    horizontalScroll(VirtualScrollView::HScrollAction::Right, 1);
    return true;

  case SB_PAGELEFT:
    horizontalScroll(VirtualScrollView::HScrollAction::PageLeft, 0);
    return true;

  case SB_PAGERIGHT:
    horizontalScroll(VirtualScrollView::HScrollAction::PageRight, 0);
    return true;

  case SB_LEFT:
    horizontalScroll(VirtualScrollView::HScrollAction::Home, 0);
    return true;

  case SB_RIGHT:
    horizontalScroll(VirtualScrollView::HScrollAction::End, 0);
    return true;

  case SB_THUMBPOSITION:
   // Intentional fall-through: horizontal data is in memory, live tracking is cheap.
   [[fallthrough]];
  case SB_THUMBTRACK:
  {
    SCROLLINFO si{};
    si.cbSize = sizeof(SCROLLINFO);
    si.fMask = SIF_TRACKPOS;
    if (GetScrollInfo(_hwnd, SB_HORZ, &si))
    {
      horizontalScroll(VirtualScrollView::HScrollAction::ThumbPosition, si.nTrackPos);
    }
    return true;
  }
  }

  return false;
}

void ContentWindow::onMouseWheel(WPARAM wParam, LPARAM /*lParam*/)
{
  const int delta{GET_WHEEL_DELTA_WPARAM(wParam)};

  if (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL)
  {
    const int clicks{delta / WHEEL_DELTA};
    const UINT cmd{static_cast<UINT>(0 < clicks ? ID_VIEW_ZOOM_IN : ID_VIEW_ZOOM_OUT)};
    const int steps{0 < clicks ? clicks : -clicks};
    for (int i{0}; i < steps; ++i)
    {
      PostMessage(_hwndParent, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
    }
    return;
  }

  const int lines{(delta / WHEEL_DELTA) * _scrollLines};

  if (lines != 0)
  {
    verticalScroll(VirtualScrollView::VScrollAction::LineDown, -lines, 0);
  }
}

void ContentWindow::onMouseHWheel(WPARAM wParam, LPARAM /*lParam*/)
{
  const int delta{GET_WHEEL_DELTA_WPARAM(wParam)};
  const int chars{delta / WHEEL_DELTA};

  if (chars != 0)
  {
    horizontalScroll(VirtualScrollView::HScrollAction::Right, -chars);
  }
}

bool ContentWindow::handleKeyDown(WPARAM wParam, LPARAM /*lParam*/)
{
  switch (wParam)
  {
  case VK_UP:
    verticalScroll(VirtualScrollView::VScrollAction::LineUp, 1, 0);
    return true;

  case VK_DOWN:
    verticalScroll(VirtualScrollView::VScrollAction::LineDown, 1, 0);
    return true;

  case VK_PRIOR:  // Page Up
    verticalScroll(VirtualScrollView::VScrollAction::PageUp, 0, 0);
    return true;

  case VK_NEXT:  // Page Down
    verticalScroll(VirtualScrollView::VScrollAction::PageDown, 0, 0);
    return true;

  case VK_HOME:
    if (GetKeyState(VK_CONTROL) < 0)
    {
      verticalScroll(VirtualScrollView::VScrollAction::Top, 0, 0);
    }
    else
    {
      horizontalScroll(VirtualScrollView::HScrollAction::Home, 0);
    }
    return true;

  case VK_END:
    if (GetKeyState(VK_CONTROL) < 0)
    {
      verticalScroll(VirtualScrollView::VScrollAction::Bottom, 0, 0);
    }
    else
    {
      horizontalScroll(VirtualScrollView::HScrollAction::End, 0);
    }
    return true;

  case VK_LEFT:
    horizontalScroll(VirtualScrollView::HScrollAction::Left, 1);
    return true;

  case VK_RIGHT:
    horizontalScroll(VirtualScrollView::HScrollAction::Right, 1);
    return true;

  case VK_ESCAPE:
    if (_selection.clearIfAny())
    {
      InvalidateRect(_hwnd, nullptr, FALSE);
    }
    return true;
  }

  return false;
}

std::pair<uint64_t, uint64_t> ContentWindow::getSelectionByteRange() const
{
  return _selection.byteRange(_lineCache);
}

void ContentWindow::selectAll()
{
  if (_selection.selectAll(_lineCache).repaint)
  {
    InvalidateRect(_hwnd, nullptr, FALSE);
  }
}

void ContentWindow::onDataReady()
{
  if (_currentFilePath.empty())
  {
    return;
  }

  unsigned count{0};
  for (auto result{_dataProvider.getData()}; !result.blocks.empty(); result = _dataProvider.getData())
  {
    // One read per call: addBlocks() orders a backward read's blocks so none of them
    // reads as a jump. Each result is a separate request, so they are not merged.
    _lineCache.addBlocks(result.blocks);
    count += static_cast<unsigned>(result.blocks.size());
  }
  _lineCache.closeBatch(_scrollView.getRenderInfo().visibleRange());
  if (const std::string changes{_lineCache.takeChangeSummary()}; !changes.empty())
  {
    SPDLOG_INFO("LineCache: {}", changes);
  }

  SPDLOG_DEBUG("ContentWindow::onDataReady blocks={}", count);
  _scrollView.setFileSize(_dataProvider.getFileMetadata().fileSize);

  // If this data was needed to complete a backward LineUp/PageUp walk that ran out
  // of cache, continue that walk now against the larger cache rather than repainting
  // with a topOffset that's still short of where it should be.
  if (auto more{_scrollView.continuePendingScroll()}; more.lines != 0 || more.bytes != 0)
  {
    requestData(more);
  }
  else
  {
    InvalidateRect(_hwnd, nullptr, FALSE);
  }
  PostMessage(_hwndParent, WM_USER_UPDATE_STATUS, 0, 0);
}

void ContentWindow::onFileOpened()
{
  auto metadata{_dataProvider.getFileMetadata()};
  if (metadata.isValid)
  {
    _currentFilePath = metadata.filePath;
    _lineCache.clear();
    _selection.clear();
    // "You are here" belongs to the previous file: kept, it would start the first
    // Find past this file's end, or part-way in
    _currentLineOffset.reset();
    // The DataProvider already has the initial data request in flight from openFile();
    // do not issue a second one here.
    (void)_scrollView.restart(metadata.filePath, metadata.fileSize, 0);
    // The command line's start, resolved in the background: it may walk the file, and the
    // view shows the top meanwhile. WM_USER_START_RESOLVED jumps there.
    if (_pendingStart)
    {
      _search.resolveStart(_notifier, _currentFilePath, _currentFormatterName, _currentFormatterOptions,
                           *_pendingStart);
    }
  }
  _pendingStart.reset();
  if (!metadata.isValid && !metadata.filePath.empty())
  {
    // The open failed. openFile() named the file before knowing; left named, the next paint
    // asked for data from a file that never opened -- an error line in the cache and a
    // "File not open" read error in the log. Back to the no-file state closeFile() leaves.
    _currentFilePath.clear();
    _bookmarkStore.setFile(L"", {});
    _lineCache.clear();
    _selection.clear();
    _currentLineOffset.reset();
    (void)_scrollView.restart(L"", 0, 0);
    InvalidateRect(_hwnd, nullptr, FALSE);
  }
  // else: close path — state was already cleared synchronously by closeFile() before
  // the async worker ran; stale WM_USER_DATA_READY messages are dropped by onDataReady().

  // Notify parent to update title bar and status bar
  PostMessage(_hwndParent, WM_USER_FILE_OPENED, 0, 0);
}

void ContentWindow::requestData(const VirtualScrollView::MoreDataRequest& more)
{
  if (more.lines == 0 && more.bytes == 0)
  {
    InvalidateRect(_hwnd, nullptr, FALSE);
    return;
  }

  const bool backward{more.direction == fview::ReadDirection::Backward};
  const bool backThenForward{more.direction == fview::ReadDirection::BackThenForward};

  // A positional jump (BackThenForward) whose viewport is already cached -- a Go To, a
  // thumb release or a search match within reach -- is served from the cache like any
  // other scroll. It used to fetch regardless, which re-read data in hand: cheap on a
  // disk, a network round trip over HTTP. Scrolling above a target the cache starts at
  // issues a normal Backward fetch, so the jump's backward context is not lost.
  // guilinux/ContentView.cpp does the same.
  const bool cacheHit{_lineCache.hasLines(more.position, more.lines, backward)};

  if (!_currentFilePath.empty() && !cacheHit)
  {
    DataProvider::DataRequest req{};
    req.position = more.position;
    req.lines = more.lines;
    req.bytes = more.bytes;
    req.direction = more.direction;

    // Advance the request position to the true gap boundary, skipping bytes the
    // cache already holds.  When the boundary line is incomplete (cut at a chunk
    // boundary) we must back up to that line's start so handleOverlapAtEnd/Front
    // can replace it with the fully-formed line from the new block.
    // Note: BackThenForward is a positional jump; skip this optimization.
    if (!backThenForward)
    {
      auto cached{_lineCache.cacheRange()};
      if (!backward && cached.start <= req.position && req.position < cached.next)
      {
        auto last{_lineCache.lastLine()};
        req.position = (!last.empty() && last.information.isIncomplete)
                         ? last.information.fileOffset
                         : cached.next;
      }
      else if (backward && cached.start < req.position && req.position <= cached.next)
      {
        auto first{_lineCache.firstLine()};
        req.position = (!first.empty() && first.information.isIncomplete)
                         ? first.information.nextOffset()
                         : cached.start;
      }
    }

    SPDLOG_DEBUG("ContentWindow::requestData offset={} lines={} bytes={} direction={}",
                req.position, req.lines, req.bytes, static_cast<int>(req.direction));
    _dataProvider.requestData(req);
  }
  else if (!_currentFilePath.empty())
  {
    // Cache hit — repaint immediately without waiting for async data
    InvalidateRect(_hwnd, nullptr, FALSE);
  }
  // No file open: nothing to display, do not trigger WM_PAINT
}

void ContentWindow::openFile(const std::wstring& filePath, size_t initialLines)
{
  // A search in flight against the previously-open file must not deliver a stale
  // WM_USER_FIND_RESULT/WM_USER_FIND_ALL_RESULT once we've switched to a different file.
  searchCancel();

  _currentFilePath = filePath;
  _bookmarkStore.setFile(filePath, _bookmarksFilePath);
  _lineCache.openBatch();
  DataProvider::DataRequest initialReq{};
  initialReq.position = 0;
  initialReq.lines = initialLines;
  _dataProvider.openFile(filePath, initialReq);
}

void ContentWindow::closeFile()
{
  // Same reasoning as openFile(): don't let an in-flight search apply its result once
  // there's no file (or a different file) open.
  searchCancel();

  _currentFilePath.clear();
  _bookmarkStore.setFile(L"", {});
  _lineCache.clear();
  _selection.clear();
  _currentLineOffset.reset();
  (void)_scrollView.restart(L"", 0, 0);  // return value intentionally ignored: no file to request
  InvalidateRect(_hwnd, nullptr, FALSE);
  _dataProvider.openFile(L"", DataProvider::DataRequest{});
}

void ContentWindow::setFormatter(const std::string& name, const fview::FormatterOptions& options)
{
  if (!name.empty())
  {
    _currentFormatterName = name;
  }
  _currentFormatterOptions = options;
  _dataProvider.setFormatter(name, options);
}

void ContentWindow::refreshData(uint64_t position, size_t lines, size_t bytes)
{
  _lineCache.clear();
  _lineCache.openBatch();
  if (!_currentFilePath.empty())
  {
    DataProvider::DataRequest request{};
    request.position = position;
    request.lines = lines;
    request.bytes = bytes;
    _dataProvider.requestData(request);
  }
}

void ContentWindow::gotoOffset(uint64_t offset)
{
  verticalScroll(VirtualScrollView::VScrollAction::Position, 0, offset);
}

void ContentWindow::setStartRequest(const fview::ExportRange& range)
{
  _pendingStart = range;
}

DataProvider::FileMetadata ContentWindow::getFileMetadata() const
{
  return _dataProvider.getFileMetadata();
}

std::wstring ContentWindow::getLastError() const
{
  return _dataProvider.getLastError();
}

void ContentWindow::invalidate()
{
  InvalidateRect(_hwnd, nullptr, FALSE);
}



void ContentWindow::setShowHorizontalScrollBar(bool show)
{
  _showHScrollBar = show;
  if (_hwnd)
  {
    ShowScrollBar(_hwnd, SB_HORZ, show ? TRUE : FALSE);
  }
}

void ContentWindow::searchFindNext(const std::wstring& query, bool caseSensitive)
{
  _search.findNext(_notifier, _currentFilePath,
                   _currentFormatterName, _currentFormatterOptions,
                   query, caseSensitive,
                   _currentLineOffset, _scrollView.getRenderInfo().topOffset);
}

void ContentWindow::searchFindPrev(const std::wstring& query, bool caseSensitive)
{
  _search.findPrev(_notifier, _currentFilePath,
                   _currentFormatterName, _currentFormatterOptions,
                   query, caseSensitive,
                   _currentLineOffset, _scrollView.getRenderInfo().topOffset);
}

void ContentWindow::searchCancel()
{
  _search.cancel();
  InvalidateRect(_hwnd, nullptr, FALSE);
}

void ContentWindow::searchStop()
{
  _search.stop();
}

bool ContentWindow::isSearchRunning() const
{
  return _search.isRunning();
}

std::wstring ContentWindow::getSearchProgress() const
{
  return _search.progressText();
}

void ContentWindow::searchBookmarkAll(const std::wstring& query, bool caseSensitive)
{
  _search.bookmarkAll(_notifier, _currentFilePath,
                      _currentFormatterName, _currentFormatterOptions,
                      query, caseSensitive);
}

std::wstring ContentWindow::getSearchStatus() const
{
  return _search.getStatus();
}

void ContentWindow::bookmarkToggle()
{
  auto renderInfo{_scrollView.getRenderInfo()};
  const uint64_t lineEnd{renderInfo.topNextOffset ? renderInfo.topNextOffset : renderInfo.topOffset + 1};
  _bookmarkStore.toggle(renderInfo.topOffset, lineEnd);
  InvalidateRect(_hwnd, nullptr, FALSE);
  PostMessage(_hwndParent, WM_USER_BOOKMARK_CHANGED, 0, 0);
}

void ContentWindow::bookmarkNext()
{
  auto renderInfo{_scrollView.getRenderInfo()};
  auto [offset, wrapped]{_bookmarkStore.next(_currentLineOffset.value_or(renderInfo.topOffset))};
  if (offset != UINT64_MAX)
  {
    SPDLOG_INFO("Bookmark next: offset {}{}", offset, wrapped ? " (wrapped)" : "");
    _currentLineOffset = offset;
    if (renderInfo.topOffset <= offset && offset <= renderInfo.bottomOffset)
    {
      InvalidateRect(_hwnd, nullptr, FALSE);
    }
    else
    {
      gotoOffset(offset);
    }
    // Every move says whether it wrapped: an empty message clears the last "wrapped".
    setStatusMessage(wrapped ? fview::m2w(fview::bookmarkSearchWrappedMessage()) : std::wstring{});
  }
}

void ContentWindow::bookmarkPrev()
{
  auto renderInfo{_scrollView.getRenderInfo()};
  auto [offset, wrapped]{_bookmarkStore.prev(_currentLineOffset.value_or(renderInfo.topOffset))};
  if (offset != UINT64_MAX)
  {
    SPDLOG_INFO("Bookmark previous: offset {}{}", offset, wrapped ? " (wrapped)" : "");
    _currentLineOffset = offset;
    if (renderInfo.topOffset <= offset && offset <= renderInfo.bottomOffset)
    {
      InvalidateRect(_hwnd, nullptr, FALSE);
    }
    else
    {
      gotoOffset(offset);
    }
    // Every move says whether it wrapped: an empty message clears the last "wrapped".
    setStatusMessage(wrapped ? fview::m2w(fview::bookmarkSearchWrappedMessage()) : std::wstring{});
  }
}

void ContentWindow::setStatusMessage(const std::wstring& message)
{
  // Posted, like every payload to the parent: the handler deletes it.
  PostMessage(_hwndParent, WM_USER_STATUS_MESSAGE, 0,
              reinterpret_cast<LPARAM>(new std::wstring{message}));  // NOLINT(cppcoreguidelines-owning-memory)
}

void ContentWindow::errorNext()
{
  errorNavigate(true);
}

void ContentWindow::errorPrev()
{
  errorNavigate(false);
}

bool ContentWindow::hasErrorLines() const
{
  return _lineCache.hasErrorLines();
}

void ContentWindow::errorNavigate(bool forward)
{
  // An error is navigable only while its line is cached, and moving to one must not read:
  // a read would ask for the failed range again. So the new top is one whose whole screen
  // is cached (cachedTopFor()), which the Position scroll serves from the cache.
  const auto renderInfo{_scrollView.getRenderInfo()};
  const auto stop{_lineCache.nextErrorLine(_currentLineOffset.value_or(renderInfo.topOffset), forward)};
  if (!stop)
  {
    return;
  }
  SPDLOG_INFO("Error {}: offset {}{}", forward ? "next" : "previous", stop->offset,
              stop->wrapped ? " (wrapped)" : "");
  _currentLineOffset = stop->offset;
  if (renderInfo.topOffset <= stop->offset && stop->offset <= renderInfo.bottomOffset)
  {
    InvalidateRect(_hwnd, nullptr, FALSE);
  }
  else
  {
    verticalScroll(VirtualScrollView::VScrollAction::Position, 0,
                   fview::cachedTopFor(_lineCache, stop->offset, renderInfo.linesVisible));
  }
  // Every move says whether it wrapped: an empty message clears the last "wrapped".
  setStatusMessage(stop->wrapped ? fview::m2w(fview::errorSearchWrappedMessage()) : std::wstring{});
}

void ContentWindow::bookmarkClear()
{
  _bookmarkStore.clear();
  InvalidateRect(_hwnd, nullptr, FALSE);
  PostMessage(_hwndParent, WM_USER_BOOKMARK_CHANGED, 0, 0);
}

void ContentWindow::bookmarkToggleSave()
{
  _bookmarkStore.setPersistence(!_bookmarkStore.isPersistenceEnabled());
  PostMessage(_hwndParent, WM_USER_BOOKMARK_CHANGED, 0, 0);
}

bool ContentWindow::isBookmarkPersistenceEnabled() const
{
  return _bookmarkStore.isPersistenceEnabled();
}

size_t ContentWindow::getBookmarkCount() const
{
  return _bookmarkStore.count();
}

const fview::Bookmarks& ContentWindow::getBookmarks() const
{
  return _bookmarkStore;
}

// Apply the Win32 side effects a SelectionController call asks for. The
// clicked-line effect also dismisses a pending search wrap — the user has
// deliberately repositioned. _activeMatch is intentionally left unchanged so
// the existing find highlight stays visible.
void ContentWindow::applySelectionEffects(const SelectionController::Effects& effects)
{
  if (effects.capture)
  {
    SetCapture(_hwnd);
  }
  if (effects.release)
  {
    ReleaseCapture();
  }
  if (effects.clickedLine.has_value())
  {
    _currentLineOffset = *effects.clickedLine;
    _search.dismissWrap();
  }
  if (effects.repaint)
  {
    InvalidateRect(_hwnd, nullptr, FALSE);
  }
}

void ContentWindow::onLButtonDown(int x, int y, WPARAM wParam)
{
  const DpiScale scale{DpiScale::of(_hwnd)};
  const SelectionPoint pt{_scrollView.hitTest(scale.dips(x), scale.dips(y), _displayStyle)};
  if (pt.lineOffset == UINT64_MAX)
  {
    return;
  }

  if (wParam & MK_CONTROL)
  {
    auto it{_lineCache.find(pt.lineOffset)};
    if (it.valid())
    {
      const uint64_t lineEnd{pt.lineOffset + (*it).information.fileBytes};
      _bookmarkStore.toggle(pt.lineOffset, lineEnd);
      InvalidateRect(_hwnd, nullptr, FALSE);
      PostMessage(_hwndParent, WM_USER_BOOKMARK_CHANGED, 0, 0);
    }
    return;
  }

  SelectionController::ClickEnvironment env{};
  env.tickNow = GetTickCount();
  env.doubleClickMs = GetDoubleClickTime();
  // The selection controller works in pixels, the unit of these metrics -- for this
  // window's DPI, not the session's.
  env.cxDoubleClick = GetSystemMetricsForDpi(SM_CXDOUBLECLK, scale.dpi);
  env.cyDoubleClick = GetSystemMetricsForDpi(SM_CYDOUBLECLK, scale.dpi);

  applySelectionEffects(_selection.buttonDown(pt, (wParam & MK_SHIFT) != 0, x, y, env, _lineCache));
}

void ContentWindow::onMouseMove(int x, int y)
{
  const DpiScale scale{DpiScale::of(_hwnd)};
  // A drag below the last line selects to its end
  const SelectionPoint pt{_scrollView.hitTest(scale.dips(x), scale.dips(y), _displayStyle,
                                        fview::BelowText::LastLineEnd)};
  applySelectionEffects(_selection.mouseMove(pt));
}

void ContentWindow::onLButtonUp()
{
  applySelectionEffects(_selection.buttonUp(_lineCache));
}

void ContentWindow::onLButtonDblClk(int x, int y)
{
  const DpiScale scale{DpiScale::of(_hwnd)};
  const SelectionPoint pt{_scrollView.hitTest(scale.dips(x), scale.dips(y), _displayStyle)};
  applySelectionEffects(_selection.doubleClick(pt, x, y, GetTickCount(), _lineCache));
}

std::string ContentWindow::getSelectionText() const
{
  return fview::w2m(_selection.text());
}

void ContentWindow::setTitles(const std::vector<fview::Title>& titles, bool show)
{
  _scrollView.setTitles(titles, show);
  InvalidateRect(_hwnd, nullptr, FALSE);
}

void ContentWindow::copyToClipboard()
{
  const std::wstring& text{_selection.text()};
  if (text.empty())
  {
    return;
  }

  if (OpenClipboard(_hwnd))
  {
    EmptyClipboard();
    const size_t byteCount{(text.size() + 1) * sizeof(wchar_t)};
    if (HGLOBAL hMem{GlobalAlloc(GMEM_MOVEABLE, byteCount)}; hMem)
    {
      if (auto* ptr{static_cast<wchar_t*>(GlobalLock(hMem))}; ptr)
      {
        memcpy(ptr, text.c_str(), byteCount);
        GlobalUnlock(hMem);
        SetClipboardData(CF_UNICODETEXT, hMem);
      }
      else
      {
        GlobalFree(hMem);
      }
    }
    CloseClipboard();
  }
}
