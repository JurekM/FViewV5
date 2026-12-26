#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Formatter.h"
#include "FormatterOptionsImpl.h"
#include "Utilities.h"

namespace fview
{
class PlainTextFormatter: public Formatter
{
public:
  PlainTextFormatter() = default;
  ~PlainTextFormatter() override = default;

  /// @brief PlainTextFormatter is moveable but not copyable.
  PlainTextFormatter(const PlainTextFormatter&) = delete;
  PlainTextFormatter& operator=(const PlainTextFormatter&) = delete;
  PlainTextFormatter(PlainTextFormatter&&) = default;
  PlainTextFormatter& operator=(PlainTextFormatter&&) = default;

  /// @brief Initialize formatter with processing request
  /// This method is probably not needed.
  bool initialize(const ProcessingRequest& request) override;

  /// @brief  Format chunk data into formatted blocks
  /// @param chunk Chunk of data to format
  /// @return The list of formatted blocks
  /// @note There may be zero or more blocks returned for each chunk.
  /// Some of the lines may contain processing error messages
  FormattedBlockList format(const ChunkPtr& chunk) override;

  /// @brief Configure internal buffer sizes, mainly used by tests.
  /// @param formattedTextBlockSize Text buffer size for each formatted block
  /// @param estimatedLineCount Estimated number of lines in a block (for reserving vector space)
  /// @param maxLineLength Maximum formatted line length (for truncation)
  void configureSizes(size_t formattedTextBlockSize,
                      size_t estimatedLineCount,
                      size_t maxLineLength)
  {
    _formattedTextBlockSize = formattedTextBlockSize;
    _formattedLineCount = estimatedLineCount;
    _maxLineLength = maxLineLength;
  }

  // Options handling
  [[nodiscard]] FormatterOptions getOptions() const override;
  void setOptions(const FormatterOptions& options) override;

private:
  // Default block size for formatted text
  size_t _formattedTextBlockSize{size_t{1024} * 1024};
  // Estimated number of lines in a block (for reserving vector space)
  size_t _formattedLineCount{_formattedTextBlockSize / 50};
  // Maximum formatted line length (for truncation)
  size_t _maxLineLength{size_t{32} * 1024};

  // Formatting options like wrapping, character translation, etc.
  // This is not yet used but will be soon.
  ProcessingRequest _options{};

  /// @brief Typed, single-source-of-truth storage for this formatter's options.
  /// getOptions()/setOptions() are the only places that translate to/from the
  /// stringly-typed FormatterOptions wire format; formatLine() consumes these
  /// fields directly, so an option that's parsed but never wired to output
  /// (see the HexDumpFormatter bug this pattern was introduced to prevent)
  /// would show up as an unused struct field instead of failing silently.
  struct Settings
  {
    bool        autoWrap{false};
    unsigned    autoWidth{80};
    bool        wrapEnabled{false};
    unsigned    wrapWidth{100};
    unsigned    tabWidth{4};
    std::string encoding{"utf-8"};
  };
  Settings _settings{};

  /// @brief Format a single line from chunk data to FormattedBlock text buffer
  /// @param descriptor Line descriptor to fill in
  /// @param data Binary chunk data
  /// @param startPos Start position in data vector
  /// @param textBuffer Text buffer to append formatted line to
  /// @return New position in data buffer after processing the line
  /// @note If the line is truncated (descritor.isTruncated is set), the caller
  /// must decide whether to discard the truncated line, allocate a new buffer and
  /// re-format the same line, or to keep the truncated line.
  /// @note This method stops at the first line terminator it encounters. It is the
  /// caller's responsibility to handle line terminators and continue processing.
  /// @note This method does not add a line terminator to the text buffer.
  size_t formatLine(const std::vector<uint8_t>& data,
                    size_t startPos,
                    LineDescriptor& descriptor,
                    std::string& textBuffer);

  /// @brief Process text data into lines
  /// @param data Binary chunk data
  /// @param chunk Chunk descriptor with metadata
  /// @return List of formatted blocks
  /// @note The _options member will be used to control formatting.
  FormattedBlockList processTextData(const std::vector<uint8_t>& data, const ChunkDescriptor& chunk);

};
}