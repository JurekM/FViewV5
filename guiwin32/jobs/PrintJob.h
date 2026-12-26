#pragma once

#include <string>
#include <vector>
#include <windows.h>

#include "Formatter.h"
#include "Manager.h"
#include "Settings.h"
#include <BackgroundJob.h>    // common
#include <ReadErrorTally.h>   // common
#include <WorkerNotifier.h>   // common
#include "rendering/FormattedDataWide.h"
#include "PrintConfiguration.h"
#include "PrintElements.h"

/// @brief Async background job: renders formatted content to a Windows printer.
/// @details Owns its own Manager instance. Does not touch DataProvider's manager.
///          showPrintDialog() must be called on the GUI thread before start().
class PrintJob : public fview::BackgroundJob
{
public:
  explicit PrintJob(HDC hdc, const PrintConfiguration& config);

  /// @brief Destructor — calls AbortDoc if running, then joins thread.
  ~PrintJob() override;

  PrintJob(const PrintJob&) = delete;
  PrintJob& operator=(const PrintJob&) = delete;

  /// @brief Show the system print dialog and start the print job if the user confirms.
  /// @details Must be called on the GUI thread.
  /// @param hDevMode Page attributes to open the dialog on — this job TAKES OWNERSHIP and
  ///        frees it on every path. nullptr means the driver's own default, which is what
  ///        this call did before the session DEVMODE existed. Whatever the user changes in
  ///        the dialog stays with this job: a lasting choice is made in Page Setup.
  /// @return Unique pointer to the running PrintJob, or nullptr if the user cancels or an error occurs.
  static std::unique_ptr<PrintJob>
  showDialogAndStart(HWND hOwner, fview::WorkerNotifier* notifier,
                      const PrintConfiguration& config, HGLOBAL hDevMode);

  /// @brief Request abort; worker calls AbortDoc and exits between pages.
  void abort();

  /// @brief Total pages rendered. Valid after the PrintDone notification.
  [[nodiscard]] size_t getPagesRendered() const;

  /// @brief The read errors on the pages printed. Valid after the PrintDone notification;
  /// a job that met any still completes, with an error line on the page for each.
  [[nodiscard]] const fview::ReadErrorTally& readErrors() const { return _readErrors; }

private:
  void start(); // Start the background worker thread.

  void workerThread();

  // The page painters live on PrintElements (PrintElements.cpp), not here: the print test
  // page draws the same furniture without being a print job.

  fview::WorkerNotifier* _notifier{nullptr};
  PrintElements   _print;  // from the constructor's printer DC and configuration
  fview::Manager  _manager{};
  DWORD           _fromPage{0};   // 1-based; 0 = all
  DWORD           _toPage{0};
  WORD            _copies{1};
  size_t          _pagesRendered{0};
  fview::ReadErrorTally _readErrors{};
};
