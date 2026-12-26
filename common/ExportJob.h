#pragma once

#include <optional>
#include <string>

#include "Formatter.h"
#include "Manager.h"
#include "BackgroundJob.h"
#include "Bookmarks.h"
#include "ReadErrorTally.h"
#include "WorkerNotifier.h"

namespace fview
{

/// @brief Parameters for a background export job.
struct ExportConfig
{
  std::string inputPath{};
  std::string outputPath{};
  std::string inputType{"auto"};
  std::string formatterName{"text"};
  FormatterOptions options{};
  uint64_t startOffset{0};
  uint64_t bytesToProcess{0};
  size_t   linesToProcess{0};
  /// Export > Bookmarked lines: a snapshot of the marks (a plain copy, as print takes). When
  /// set, only the marked lines are written and the three fields above are not read.
  std::optional<Bookmarks> bookmarks{};
  WorkerNotifier* notifier{nullptr};  ///< Receives ExportProgress / ExportDone
  int      progressIntervalMs{500};
};

/// @brief Async background job: streams formatted content to a file.
/// @details Owns its own Manager instance. Does not touch DataProvider's manager.
class ExportJob : public BackgroundJob
{
public:
  explicit ExportJob(ExportConfig config);

  /// @brief Export through @p manager instead of a default one: the seam for a test to
  /// fail reads on demand (a Manager built with a ReaderFactory, FaultInjectingChunkReader.h).
  ExportJob(ExportConfig config, Manager manager);

  /// @brief Destructor — joins worker thread if still running.
  ~ExportJob() override;

  ExportJob(const ExportJob&) = delete;
  ExportJob& operator=(const ExportJob&) = delete;

  /// @brief Start the background worker thread.
  void start();

  /// @brief Request cancellation; worker checks between chunks.
  void cancel();

  /// @brief Total lines written. Valid after the ExportDone notification.
  [[nodiscard]] size_t getLinesWritten() const;

  /// @brief The read errors met. Valid after the ExportDone notification; a job that met
  /// any still completes, with an "ERROR: " line in the output for each.
  [[nodiscard]] const ReadErrorTally& readErrors() const
  {
    return _readErrors;
  }

private:
  void workerThread();

  ExportConfig     _config{};
  Manager          _manager{};
  size_t           _linesWritten{0};
  ReadErrorTally   _readErrors{};
};

}  // namespace fview
