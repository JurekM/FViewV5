#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "Formatter.h"
#include "Manager.h"
#include "ReadErrorTally.h"

namespace fview
{

struct SearchMatch
{
  uint64_t lineOffset{0};    // fileOffset of the matching line (pass to gotoOffset)
  uint64_t lineEnd{0};       // lineOffset + fileBytes — start of next line
  size_t   byteStart{0};     // UTF-8 byte offset of match within FormattedLine::text
  size_t   byteLength{0};    // byte length of match in the UTF-8 line text
  size_t   wcharStart{0}; // UTF-16 code unit offset of match within the line
  size_t   wcharLength{0};// UTF-16 code unit count of match
};

/// @brief Whether @p line contains @p query, as Find matches it: exactly when
/// @p caseSensitive, otherwise with ASCII case folding. The one matching rule, shared by
/// SearchEngine and the export walk's --find / --matching, so they cannot disagree.
[[nodiscard]] bool lineContains(std::string_view line, std::string_view query, bool caseSensitive);

/// @details A read error does not end a search: the failed range is skipped, counted in the
/// optional @p errors tally, and the walk tries the next chunk, to the end of the file or
/// the match. Errors are counted
/// only as far as the search went: a match found first leaves later errors unmet.
class SearchEngine
{
public:
  /// Polled between chunk-windows by long-running scans; return true to stop
  /// early. Empty function = never cancel.
  using CancelCheck = std::function<bool()>;

  /// Told once per chunk-window, where the cancel check is, how far a scan has come:
  /// @p done of @p total bytes of the range it walks. Empty function = not told.
  using ProgressReport = std::function<void(uint64_t done, uint64_t total)>;

  SearchEngine() = default;

  /// @brief Search through readers from @p readerFactory: the seam for a test to fail reads
  /// on demand (FaultInjectingChunkReader.h), as Manager's own constructor is.
  explicit SearchEngine(Manager::ReaderFactory readerFactory)
    : _readerFactory{std::move(readerFactory)}
  {}

  // Find first match in any line at or after fromFileOffset.
  // With caseSensitive=false the query is lowercased here; pass it as typed.
  // shouldCancel is polled between chunk-windows; a cancel returns nullopt.
  [[nodiscard]] std::optional<SearchMatch> findNext(
    const std::string& filePath,
    const std::string& formatterName,
    const FormatterOptions& options,
    uint64_t fromFileOffset,
    const std::string& query,
    bool caseSensitive,
    const CancelCheck& shouldCancel = {},
    ReadErrorTally* errors = nullptr,
    const ProgressReport& progress = {}) const;

  // Find last match in any line strictly before beforeFileOffset.
  // Scans backward in chunks. shouldCancel as in findNext.
  [[nodiscard]] std::optional<SearchMatch> findPrev(
    const std::string& filePath,
    const std::string& formatterName,
    const FormatterOptions& options,
    uint64_t beforeFileOffset,
    const std::string& query,
    bool caseSensitive,
    const CancelCheck& shouldCancel = {},
    ReadErrorTally* errors = nullptr,
    const ProgressReport& progress = {}) const;

  // Find all matching lines in the entire file, one chunk-window at a time
  // (memory stays O(one chunk + matches), never the whole formatted file).
  // Returns at most one SearchMatch per source line (first occurrence per line).
  // A cancel mid-scan returns an empty vector — partial results would bookmark
  // an arbitrary subset of the file.
  [[nodiscard]] std::vector<SearchMatch> findAll(
    const std::string& filePath,
    const std::string& formatterName,
    const FormatterOptions& options,
    const std::string& query,
    bool caseSensitive,
    const CancelCheck& shouldCancel = {},
    ReadErrorTally* errors = nullptr,
    const ProgressReport& progress = {}) const;

private:
  [[nodiscard]] Manager makeManager() const
  {
    return _readerFactory ? Manager{_readerFactory} : Manager{};
  }

  Manager::ReaderFactory _readerFactory{};
};

} // namespace fview
