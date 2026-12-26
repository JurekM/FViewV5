// DataProviderT.h
// On-demand file data provider core — the worker-thread request/session state
// machine shared by all GUIs. Encoding-templated (5b-0 pattern): the Windows
// GUI wraps DataProviderT<wchar_t> with a UTF-16 block converter
// (guiwin32/DataProvider.h adapter); a UTF-8 GUI uses DataProviderT<char> with the
// identity converter. Explicit instantiations live at the bottom of
// DataProviderT.cpp.
//
// Note the filename: this cannot be DataProvider.h because guiwin32/DataProvider.h
// (the Win32 adapter) lives at another include-path root and the two would be
// ambiguous — unlike LineCache.h, where the gui shim sits in a subdirectory.

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "FormattedData.h"
#include "Manager.h"
#include "ReadDirection.h"
#include "WorkerNotifier.h"

namespace fview
{

/// @brief How much of the file the display's line cache may span (LineCacheT::setMaxBytes()):
/// three chunks -- room for a jump's two-chunk read, one back for context and one forward, and
/// a chunk beside it, so paging on from there is usually a cache hit. Whole chunks, so it
/// means the same in Debug's 4 KB as in Release's 4 MB. What is on screen and what was just
/// read are kept regardless (LineCacheT::closeBatch()). It replaced a 2,000-line limit, which
/// a Release block of ~14,000 lines could never meet.
inline constexpr uint64_t DISPLAY_CACHE_BYTES{3 * Manager::DEFAULT_CHUNK_SIZE};

/// @brief Provides on-demand file data to a GUI with random access support
/// @details
/// Bridges a GUI and the backend Manager using a demand-driven approach:
/// responds to specific data requests at arbitrary file offsets.
///
/// Key features:
/// - Random access: jump to any file position
/// - Session tracking: automatic invalidation on file change
/// - Multi-request: queue multiple requests (read-ahead, printing)
/// - No flicker: file open includes the initial data request
///
/// Thread safety:
/// - GUI thread calls: openFile(), requestData(), getFileMetadata(), getData()
/// - Worker thread processes requests in the background and reports through
///   the WorkerNotifier (FileOpened / DataReady) — results are then pulled
///   with getData(); the notification is only a wakeup signal
/// - All shared data protected by mutexes
template <typename CharT>
class DataProviderT
{
public:
  using BlockPtrT = std::shared_ptr<FormattedBlockT<CharT>>;

  /// Runs on the worker thread; converts a backend UTF-8 block to the GUI's
  /// block type. CharT=char callers pass the identity function.
  using BlockConverter = std::function<BlockPtrT(const FormattedBlockPtr&)>;

  /// @brief File metadata returned to the GUI (UTF-8 strings)
  struct FileMetadata
  {
    uint64_t fileSize{0};
    std::string filePath{};
    std::string message{};
    bool isValid{false};
  };

  /// @brief Request for data at a specific file location
  struct DataRequest
  {
    uint64_t position{0};
    size_t lines{0};
    size_t bytes{0};        // 0 = no limit
    ReadDirection direction{ReadDirection::Forward};

    bool operator==(const DataRequest&) const = default;

    /// @brief Whether reading this request also reads everything @p other asks for: the
    /// same place, quotas at least as large, and the same direction -- or a back-then-forward
    /// read against a forward one, since its forward phase reads forward from the same place
    /// with the quota reset. Manager reads chunks until a quota is met, so the larger quota's
    /// read is a superset. A zero quota is not "unlimited" here -- with both zero a read is
    /// one chunk -- so it covers only zero.
    [[nodiscard]] bool covers(const DataRequest& other) const
    {
      const bool sameWay{direction == other.direction
                         || (direction == ReadDirection::BackThenForward
                             && other.direction == ReadDirection::Forward)};
      return position == other.position && sameWay && other.lines <= lines && other.bytes <= bytes;
    }
  };

  /// @brief Result data from the worker
  struct DataResult
  {
    std::vector<BlockPtrT> blocks{};
    DataRequest request{};  // the request that produced these blocks
  };

  /// @brief Starts the worker thread
  explicit DataProviderT(BlockConverter convert);

  /// @brief Stops the worker thread
  ~DataProviderT();

  // Non-copyable, non-moveable (contains thread)
  DataProviderT(const DataProviderT&) = delete;
  DataProviderT& operator=(const DataProviderT&) = delete;
  DataProviderT(DataProviderT&&) = delete;
  DataProviderT& operator=(DataProviderT&&) = delete;

  /// @brief Set the notifier that receives FileOpened / DataReady events.
  /// Must outlive this provider. Null (the default) drops notifications.
  void setNotifier(WorkerNotifier* notifier);

  /// @brief Set formatter by name with options
  /// @param name Formatter name like "text" or "hex", or empty if only options change
  /// @note If the name is empty, only options are updated. If the name is not
  /// empty, a new formatter is created even if the name matches the current one.
  /// @note Does not restart data access; waits for the GUI to request data again.
  void setFormatter(const std::string& name, const FormatterOptions& options);

  /// @brief Open file with initial data request (non-blocking)
  /// @details Discards all pending requests/results (new session). Notifies
  /// FileOpened when metadata is ready, DataReady when the initial data is.
  /// An empty path closes the current file.
  void openFile(const std::string& filePath, const DataRequest& request);

  /// @brief Request data at a specific location (non-blocking)
  /// @details Adds the request to the queue (FIFO). Notifies DataReady per result.
  void requestData(const DataRequest& request);

  /// @brief Get file metadata (called after FileOpened)
  [[nodiscard]] FileMetadata getFileMetadata() const;

  /// @brief Get completed data (called after DataReady)
  /// @details Returns data for one completed request; ownership transfers to
  /// the caller. Stale results from a previous session are already erased.
  [[nodiscard]] DataResult getData();

  /// @brief Get last error message if any
  [[nodiscard]] std::string getLastError() const;

  /// @brief Number of requests waiting in the queue (diagnostics / testing)
  [[nodiscard]] size_t queuedRequestCount() const;

  /// @brief Shutdown worker thread (called by destructor)
  void shutdown();

private:
  /// What one pass of the worker took from the shared state, under the lock.
  struct WorkerPass
  {
    DataRequest request{};
    uint64_t generation{0};  ///< _jumpGeneration when the pass took its request
    bool newFile{false};
    bool haveRequest{false};
    bool haveFormatter{false};
    bool haveOptions{false};
  };

  /// @brief Worker thread function - processes file requests, one pass at a time
  void workerThread();

  /// @brief Wait for work, then take it: the new file, formatter and options, and the next
  /// request. Empty when the provider is shutting down.
  [[nodiscard]] std::optional<WorkerPass> takeWork();

  /// @brief Take a new formatter or new options into the provider's own (lock held).
  void takeFormatterChanges(WorkerPass& pass);

  /// @brief Stop reading the current file and start the new one, or close it when there is none.
  void openFile(const DataRequest& request);

  /// @brief Give the Manager the formatter and options the pass took.
  void applyFormatter(bool newFormatter, bool newOptions);

  /// @brief Read what the request needs, and deliver it unless a jump made it obsolete.
  void readAndDeliver(const DataRequest& request, uint64_t generation);

  /// @brief Convert every block Manager returned into the result; the lines they hold.
  unsigned convertBlocks(DataResult& data);

  /// @brief Wake up the worker thread
  void wakeup();

  /// @brief Fire a notification if a notifier is attached
  void notifyEvent(NotifyEvent event);

  // The display formatter's options for the log: its defaults filled in, plus the runtime
  // ('*') keys this provider was given, such as the autowrap width.
  [[nodiscard]] std::string effectiveOptions() const;

  /// @brief Set error message
  void setError(const std::string& message);

  // Block conversion hook (worker thread only)
  BlockConverter _convert{};

  // Notification target (set once by the GUI before use, like the old HWND)
  WorkerNotifier* _notifier{nullptr};

  // Backend manager (accessed only by worker thread)
  Manager _manager{};

  // Worker thread control
  std::thread _workerThread{};
  std::atomic<bool> _running{false};

  // Internal data access guard
  mutable std::mutex _dataMutex{};
  std::condition_variable _dataCV{};

  // New file request
  std::string _newFilePath{};
  std::string _newFormatterName{};
  FormatterOptions _newFormatterOptions{};
  bool _wakeupRequested{false};
  bool _mustEraseResults{false};
  bool _newFileSet{false};  // true when openFile() was called, even with empty path

  std::string _filePath{};
  std::string _formatterName{"text"};
  FormatterOptions _formatterOptions{};

  // File metadata (worker writes, GUI reads)
  FileMetadata _metadata{};

  std::string _lastError{};

  // List of pending requests
  std::deque<std::shared_ptr<DataRequest>> _requestQueue{};
  std::deque<std::shared_ptr<DataResult>> _resultQueue{};

  // The request the worker is currently processing; requestData() coalesces
  // against it the same way it coalesces against waiting requests, so a
  // repaint or input tick racing the in-flight read cannot duplicate it.
  std::optional<DataRequest> _activeRequest{};

  // Counts jumps (back-then-forward requests). A jump makes every older read obsolete: it
  // clears the queues, and a read already in flight when it arrived -- which cannot be
  // interrupted -- has its result dropped instead of delivered. Held F2 queued a jump per
  // key repeat, and each stale result started the cache over at a place the view had left.
  uint64_t _jumpGeneration{0};
};

}  // namespace fview
