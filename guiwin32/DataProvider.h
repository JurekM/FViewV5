// DataProvider.h
// Win32 adapter over the portable provider core (common/DataProviderT.h).
// Keeps the original UTF-16/HWND public API for ContentWindow: wide strings in,
// FormattedBlockWide blocks out, WM_USER_FILE_OPENED / WM_USER_DATA_READY posted
// to the notify window (via WinMessageNotifier). All request/session/queue
// logic lives in fview::DataProviderT<wchar_t>, constructed with convertToWide
// as the per-block converter (runs on the worker thread, as before).

#pragma once

#include <windows.h>
#include <string>

#include "rendering/FormattedDataWide.h"
#include "WinMessageNotifier.h"
#include <DataProviderT.h>  // common

/// @brief Provides on-demand file data to GUI with random access support
/// @details See fview::DataProviderT for the semantics; this adapter only
/// converts strings at the boundary and wires the Win32 message notifier.
class DataProvider
{
public:
  using Core = fview::DataProviderT<wchar_t>;

  /// @brief File metadata structure returned to GUI
  struct FileMetadata
  {
    uint64_t fileSize{0};
    std::wstring filePath{};
    std::wstring message{};
    bool isValid{false};
  };

  /// @brief Request for data at specific file location
  struct DataRequest
  {
    uint64_t position{0};
    size_t lines{0};
    size_t bytes{0};        // 0 = no limit
    fview::ReadDirection direction{fview::ReadDirection::Forward};
  };

  /// @brief Result data from worker
  struct DataResult
  {
    fview::FormattedBlockWideList blocks{};
  };

  DataProvider();
  ~DataProvider() = default;

  // Non-copyable, non-moveable (contains thread)
  DataProvider(const DataProvider&) = delete;
  DataProvider& operator=(const DataProvider&) = delete;
  DataProvider(DataProvider&&) = delete;
  DataProvider& operator=(DataProvider&&) = delete;

  /// @brief Configuration: set window to notify when data ready
  void setNotifyWindow(HWND hWnd);

  /// @brief Set formatter by name with options (see DataProviderT::setFormatter)
  void setFormatter(const std::string& name, const fview::FormatterOptions& options);

  /// @brief Open file with initial data request (non-blocking).
  /// Posts WM_USER_FILE_OPENED, then WM_USER_DATA_READY for the initial data.
  void openFile(const std::wstring& filePath, const DataRequest& request);

  /// @brief Request data at specific location (non-blocking).
  /// Posts WM_USER_DATA_READY when data is ready.
  void requestData(const DataRequest& request);

  /// @brief Get file metadata (called after WM_USER_FILE_OPENED)
  [[nodiscard]] FileMetadata getFileMetadata() const;

  /// @brief Get completed data (called after WM_USER_DATA_READY)
  [[nodiscard]] DataResult getData();

  /// @brief Get last error message if any
  [[nodiscard]] std::wstring getLastError() const;

  /// @brief Shutdown worker thread
  void shutdown();

private:
  [[nodiscard]] static Core::DataRequest toCore(const DataRequest& request);

  WinMessageNotifier _notifier{};
  Core _core{[](const fview::FormattedBlockPtr& block) { return fview::convertToWide(block); }};
};
