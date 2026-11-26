#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Formatter.h"
#include "FormatterOptionsImpl.h"
#include "Utilities.h"

namespace fview
{
class HexDumpFormatter: public Formatter
{
public:
  HexDumpFormatter() = default;
  ~HexDumpFormatter() override = default;

  /// @brief  HexDumpFormatter is moveable but not copyable.
  HexDumpFormatter(const HexDumpFormatter&) = delete;
  HexDumpFormatter& operator=(const HexDumpFormatter&) = delete;
  HexDumpFormatter(HexDumpFormatter&&) = default;
  HexDumpFormatter& operator=(HexDumpFormatter&&) = default;

  // Initialize formatter with processing request
  bool initialize(const ProcessingRequest& request) override;

  // Format chunk data into formatted blocks
  FormattedBlockList format(const ChunkPtr& chunk) override;

  // Options handling
  [[nodiscard]] FormatterOptions getOptions() const override;
  void setOptions(const FormatterOptions& options) override;

private:
  // Formatting options like wrapping, character translation, etc.
  // This is not yet used but will be soon.
  ProcessingRequest _options{};

  /// @brief Typed, single-source-of-truth storage for this formatter's options.
  /// See PlainTextFormatter::Settings for the rationale.
  struct Settings
  {
    unsigned bytesPerLine{32};
    bool     uppercase{true};
    unsigned groupBy{8};
  };
  Settings _settings{};

  static constexpr size_t DEFAULT_BYTES_PER_LINE = 32;

  // Process binary data into hex dump lines (uses _bytesPerLine/_uppercase/_groupBy)
  [[nodiscard]] FormattedBlockList processHexData(const std::vector<uint8_t> &data,
                                                  const ChunkDescriptor &chunk) const;

  // Format single hex dump line (uses _bytesPerLine/_uppercase/_groupBy)
  std::string formatHexLine(const uint8_t* data, size_t dataSize, uint64_t fileOffset) const;

  // Convert byte to hex string (uses _uppercase)
  [[nodiscard]] std::string byteToHex(uint8_t byte) const;

  // Convert file offset to 8-character hex string
  static std::string offsetToHex(uint64_t offset);

};
}