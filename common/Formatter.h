#pragma once

#include <map>
#include "Chunk.h"
#include "FormattedData.h"
#include "ProcessingRequest.h"
#include "Utilities.h"

namespace fview
{

/// @brief Abstract base class for data formatters
/// @details
/// There will be multiple formatters all sharing this interface. As a rule formatters
/// are no thread safe. IF multiple formatting jobs are needed concurrently, create
/// multiple instances of the formatter.
/// Formatters are not copyable.

using FormatterOptions = std::map<std::string, std::string>;

class Formatter
{
public:
  virtual ~Formatter() = default;

  /// @brief Formatter is moveable but not copyable.
  Formatter(const Formatter&) = delete;
  Formatter& operator=(const Formatter&) = delete;
  Formatter(Formatter&&) = default;
  Formatter& operator=(Formatter&&) = default;

  /// @brief Initialize formatter with processing request
  /// @param request Processing request with parameters
  /// @return true if initialization was successful
  /// @note ProcessingRequest will be extended to contain formatting options
  /// like wrapping, character translation, etc. Probably we will clone it
  /// or make a specialized version for formatters (FormattingRequest ?).
  [[nodiscard]] virtual bool initialize(const ProcessingRequest& request) = 0;
  
  /// @brief Get current options
  /// @details Returns defaults when called on freshly constructed instance.
  ///          Do NOT include runtime-injected options (those starting with '*').
  /// @return Map of "name:type" -> "value"
  [[nodiscard]] virtual FormatterOptions getOptions() const = 0;

  /// @brief Apply options with validation
  /// @details Validates, clamps, and stores options internally.
  ///          Handles runtime-injected options (those starting with '*').
  ///          Can be called with just one option to change single setting.
  /// @param options User-provided options (may contain invalid values)
  virtual void setOptions(const FormatterOptions& options) = 0;

  /// @brief Format chunk data into formatted blocks
  /// @param chunk Chunk of data to format
  /// @return The list of formatted blocks
  /// @note There may be zero or more blocks returned for each chunk.
  /// Some of the lines may contain processing error messages
  [[nodiscard]]
  virtual FormattedBlockList format(const ChunkPtr& chunk) = 0;

  /// @brief The text of a failed read's error line: where it is, how much it stands for,
  /// and why -- "Read error at 7.7 KB-11.7 KB (4.0 KB): <reason>", with an en dash. Sizes
  /// read as the status bar's do (formatBytes()); the exact offsets are in the gutter and
  /// the log.
  [[nodiscard]] static std::string readErrorText(const ChunkDescriptor& descriptor)
  {
    // The en dash as UTF-8 bytes: the build sets no source character set, so a literal
    // one would depend on how each compiler reads this file.
    constexpr const char* EN_DASH{"\xE2\x80\x93"};
    const uint64_t start{descriptor.errorStart};
    const uint64_t end{start < descriptor.errorEnd ? descriptor.errorEnd : start};
    return "Read error at " + formatBytes(start) + EN_DASH + formatBytes(end) + " ("
           + formatBytes(end - start) + "): " + descriptor.errorMessage;
  }

protected:
  // Default constructor for derived classes
  Formatter() = default;

  /// @brief What every formatter returns for a failed read: one error line covering the
  /// chunk's error extent (see setErrorExtent() in Chunk.h), saying so in readErrorText().
  [[nodiscard]] static FormattedBlockList readErrorBlocks(const ChunkDescriptor& descriptor)
  {
    return {FormattedBlock::errorBlock(readErrorText(descriptor),
                                       ByteRange{.start = descriptor.errorStart,
                                                 .next = descriptor.errorEnd},
                                       descriptor.isLastChunk)};
  }
};
}