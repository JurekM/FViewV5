#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "HexDumpFormatter.h"

namespace fview
{

std::string HexDumpFormatter::byteToHex(uint8_t byte) const
{
  static constexpr std::string_view UPPER_HEX_DIGITS{"0123456789ABCDEF"};
  static constexpr std::string_view LOWER_HEX_DIGITS{"0123456789abcdef"};
  const std::string_view hexDigits{_settings.uppercase ? UPPER_HEX_DIGITS : LOWER_HEX_DIGITS};
  std::string hex{"00"};
  hex[0] = hexDigits[(static_cast<unsigned>(byte) >> 4U) & 0x0FU];
  hex[1] = hexDigits[byte & 0x0FU];
  return hex;
}

std::string HexDumpFormatter::offsetToHex(uint64_t offset)
{
  const static char HEX_DIGITS[17]{"0123456789ABCDEF"};

  const unsigned bits{64U - static_cast<unsigned>(std::countl_zero(offset))};
  const unsigned hexDigitsCount{std::max(8U, (bits + 3U) / 4U)};

  std::string hex(hexDigitsCount, '0');
  for (unsigned i{0}; i < hexDigitsCount; ++i)
  {
    hex[hexDigitsCount - 1 - i] = HEX_DIGITS[(offset >> (i * 4)) & 0x0FU];
  }
  return hex;
}

bool HexDumpFormatter::initialize(const ProcessingRequest& request)
{
  // Save formatting options for future use.
  _options = request;
  return _options.formatType == "hex";
}

FormattedBlockList HexDumpFormatter::format(const ChunkPtr& chunk)
{
  if (!chunk)
  {
    return {FormattedBlock::errorBlock("[ERROR: Null chunk provided]")};
  }

  if (chunk->descriptor.isError)
  {
    return readErrorBlocks(chunk->descriptor);
  }

  return processHexData(chunk->data, chunk->descriptor);
}

FormattedBlockList HexDumpFormatter::processHexData(const std::vector<uint8_t>& data, const ChunkDescriptor& chunk) const
{
  FormattedBlockList blocks;
  auto block{std::make_shared<FormattedBlock>()};

  std::ostringstream textBuffer;
  uint64_t currentOffset{chunk.fileOffset};
  size_t bufferOffset{0};

  // Process data in bytesPerLine-sized chunks
  for (size_t i{0}; i < data.size(); i += _settings.bytesPerLine)
  {
    const size_t lineSize{std::min(static_cast<size_t>(_settings.bytesPerLine), data.size() - i)};

    // Format hex dump line
    std::string hexLine{formatHexLine(&data[i], lineSize, currentOffset)};
    hexLine += '\0'; // Null terminate
    textBuffer << hexLine;

    // Create line descriptor
    LineDescriptor lineDesc{};
    lineDesc.fileOffset = currentOffset;
    lineDesc.fileBytes = lineSize;
    lineDesc.bufferOffset = bufferOffset;
    lineDesc.lineLength = hexLine.length() - 1; // Exclude null terminator
    lineDesc.isErrorMessage = false;

    block->lines.push_back(lineDesc);

    bufferOffset += hexLine.length();
    currentOffset += lineSize;
  }

  // Handle empty data case
  if (data.empty())
  {
    const std::string emptyLine{};
    textBuffer << emptyLine;

    LineDescriptor lineDesc{};
    lineDesc.fileOffset = chunk.fileOffset;
    lineDesc.fileBytes = 0;
    lineDesc.bufferOffset = 0;
    lineDesc.lineLength = 0;
    lineDesc.isEndOfFile = chunk.isLastChunk;
    lineDesc.isErrorMessage = false;

    block->lines.push_back(lineDesc);
  }
  else if (!block->lines.empty())
  {
    // Mark the last line as end of file
    block->lines.back().isEndOfFile = chunk.isLastChunk;
  }

  block->textBuffer = textBuffer.str();
  blocks.push_back(block);

  return blocks;
}

std::string HexDumpFormatter::formatHexLine(const uint8_t* data, size_t dataSize, uint64_t fileOffset) const
{
  std::ostringstream line;

  // File offset (8 hex digits)
  line << offsetToHex(fileOffset) << ": ";

  // Hex bytes (bytesPerLine bytes, grouped every groupBy bytes)
  for (size_t i{0}; i < _settings.bytesPerLine; ++i)
  {
    if (i < dataSize)
    {
      line << byteToHex(data[i]);
    }
    else
    {
      line << "  "; // Padding for incomplete lines
    }

    // Add space after each byte, extra space every groupBy bytes
    if (i < _settings.bytesPerLine - 1)
    {
      line << " ";
      if (_settings.groupBy != 0 && (i + 1) % _settings.groupBy == 0)
      {
        line << " ";
      }
    }
  }

  // Separator between hex and text
  line << " |";

  // ASCII representation
  for (size_t i{0}; i < _settings.bytesPerLine; ++i)
  {
    if (i < dataSize)
    {
      line << fview::toDisplayChar(data[i]);
    }
    else
    {
      line << " "; // Padding for incomplete lines
    }
  }

  line << "|";

  return line.str();
}

//=============================================================================
// Handling of formater settings
//=============================================================================

FormatterOptions HexDumpFormatter::getOptions() const
{
  using namespace fview::optionNames;

  FormatterOptions options;
  options[BYTES_PER_LINE] = std::to_string(_settings.bytesPerLine);
  options[UPPERCASE] = _settings.uppercase ? "true" : "false";
  options[GROUP_BY] = std::to_string(_settings.groupBy);

  return options;
}

void HexDumpFormatter::setOptions(const FormatterOptions& options)
{
  using namespace fview;
  using namespace fview::optionNames;

  auto bytesName{splitOptionName(BYTES_PER_LINE).first};
  auto uppercaseName{splitOptionName(UPPERCASE).first};
  auto groupByName{splitOptionName(GROUP_BY).first};

  for (const auto& [key, value] : options)
  {
    auto [name, type] = splitOptionName(key);

    if (name == bytesName)
    {
      _settings.bytesPerLine = std::max(1U, convert(value, _settings.bytesPerLine));
    }
    if (name == uppercaseName)
    {
      _settings.uppercase = convert(value, _settings.uppercase);
    }
    if (name == groupByName)
    {
      _settings.groupBy = std::max(1U, convert(value, _settings.groupBy));
    }
  }
}

}
