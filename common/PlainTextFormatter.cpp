#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <vector>

#include "PlainTextFormatter.h"

namespace fview
{

bool PlainTextFormatter::initialize(const ProcessingRequest& request)
{
  // Save formatting options for future use.
  _options = request;
  return _options.formatType == "text";
}

FormattedBlockList PlainTextFormatter::format(const ChunkPtr& chunk)
{
  if (!chunk)
  {
    return {FormattedBlock::errorBlock("[ERROR: Null chunk provided]")};
  }

  if (chunk->descriptor.isError)
  {
    return readErrorBlocks(chunk->descriptor);
  }

  return processTextData(chunk->data, chunk->descriptor);
}

FormattedBlockList PlainTextFormatter::processTextData(const std::vector<uint8_t>& data, const ChunkDescriptor& chunk)
{
  FormattedBlockList blocks;
  FormattedBlockPtr block{};
  LineDescriptor starter{};
  starter.fileOffset = chunk.fileOffset;

  size_t chunkOffset{0};
  if (chunk.readBackward && chunk.fileOffset != 0)
  {
    // The start of the chunk is not guaranteed to be the start of a line - unless this
    // chunk starts at file offset 0, in which case byte 0 is always an unambiguous line
    // start and there is nothing to trim (skipped via the fileOffset != 0 check above).
    // Otherwise we should scan forward to the first line terminator and start from there.
    // However, we must not do that if lines are very large compared to the chunk size
    // because we would make no progress.
    // The heuristic here is to check if we have three newlines in the chunk.
    // That indicates at least two complete lines.
    size_t newlineCount{0};
    size_t firstNewLine{0};
    for (size_t i{0}; newlineCount < 3 && i < data.size(); ++i)
    {
      if (data[i] == '\n' || data[i] == '\r')
      {
        ++newlineCount;
        if (i+1 < data.size() && data[i] == '\r' && data[i+1] == '\n')
        {
          ++i; // Skip LF in CRLF
        }
        if (newlineCount == 1)
        {
          firstNewLine = i + 1;
        }
      }
    }

    if (3 <= newlineCount)
    {
      chunkOffset = firstNewLine;
      starter.fileOffset += static_cast<uint64_t>(chunkOffset);
    }
  }

  // Tracks the actual file offset of the next line to be written, persisting across block boundaries.
  // Cannot use `previous.fileOffset + previous.fileBytes` for this because `previous` falls back to
  // `starter` (fileOffset=chunk.fileOffset, fileBytes=0) each time a new block is started, resetting
  // the file offset incorrectly.
  uint64_t nextFileOffset{starter.fileOffset};

  // We are tracking if the last line was terminated with CR/LF.
  bool previousHadCrLf{false};

  for (; chunkOffset < data.size(); )
  {
    if (block && block->textBuffer.capacity() <= (block->textBuffer.size() + 4))
    {
      // Current block is full - start a new one
      block.reset();
    }
    if (!block)
    {
      block = std::make_shared<FormattedBlock>();
      block->textBuffer.reserve(_formattedTextBlockSize);
      block->lines.reserve(_formattedLineCount);
      blocks.push_back(block);
    }

    const bool notFirstLineInBlock{!block->lines.empty()};
    const LineDescriptor& previous{blocks.back()->lines.empty() ? starter : blocks.back()->lines.back()};
    LineDescriptor descriptor{};
    descriptor.fileOffset = nextFileOffset;
    descriptor.bufferOffset = previous.bufferOffset + previous.lineLength + (notFirstLineInBlock ? 1U : 0U);

    auto previousTextSize{block->textBuffer.size()};
    size_t newChunkOffset{formatLine(data, chunkOffset, descriptor, block->textBuffer)};

    if (descriptor.isTruncated && descriptor.lineLength < _maxLineLength && !block->lines.empty())
    {
      // Line did not fit in the buffer - discard it and return what we have so far
      block.reset();                // This block is already in the list, so it is kept, here we request a new one
      newChunkOffset = chunkOffset; // Re-process the same data in the next block
      continue;
    }

    descriptor.fileBytes = newChunkOffset - chunkOffset;                  // Number of file bytes consumed for this line
    descriptor.lineLength = block->textBuffer.size() - previousTextSize;  // This is just the text size, not including null terminator
    block->textBuffer.push_back('\0');                                    // Null-terminate the line, may reallocat ethe buffer, need to address it

    bool haveCr{false};
    bool haveLf{false};

    // Consume the CR line terminator
    if (newChunkOffset < data.size() && data[newChunkOffset] == '\r')
    {
      ++descriptor.fileBytes;
      ++newChunkOffset;
      haveCr = true;
    }

    // Consume the LF line terminator even if CR was already consumed (CRLF)
    if (newChunkOffset < data.size() && data[newChunkOffset] == '\n')
    {
      ++descriptor.fileBytes;
      ++newChunkOffset;
      haveLf = true;
    }

    // In case the file is CR/LF terminated, we must detect the case where the CR is the last byte
    // in the chunk and the LF is the first byte in the next chunk. This results in an empty line
    // generated from that chunk starting with LF.
    // We want, instead, the last line marked "incomplete". This will cause the manager to restart
    // formatting at the start of the last line not on the next byte in the file. That will properly
    // consume the CR/LF.
    // We will not detect CR/LF split if this is the first line in the chunk. In that case we do not
    // even want to mark the line as incomplete because restarting at the top of the same line would
    // just create an endless loop.
    // Another possibility of an infinite loop is a file larger than the chunk and having no newlines.
    // The first chunk produces an incomplete line, the manager restarts at the same offset, and we
    // are back to the start. We should add a guard against such loop somewhere.
    const bool haveNewLine{(haveCr || haveLf) && (!previousHadCrLf || haveLf)};
    previousHadCrLf = haveCr && haveLf;

    // Line is incomplete only if: no newline AND not wrapped AND not last chunk
    descriptor.isIncomplete = !haveNewLine && !descriptor.isWrapped && !chunk.isLastChunk;

    block->lines.emplace_back(descriptor);
    nextFileOffset = descriptor.fileOffset + descriptor.fileBytes;

    if (newChunkOffset == chunkOffset)
    {
      // No progress - this should not happen, but to avoid infinite loop, we break here
      const size_t messageOffset{block->textBuffer.size()};
      block->textBuffer.append("[ERROR: Unable to process data]");
      LineDescriptor error{};
      error.fileOffset = descriptor.fileOffset;
      error.bufferOffset = messageOffset;
      error.fileBytes = 0;
      error.lineLength = block->textBuffer.size() - messageOffset;
      error.isErrorMessage = true;
      block->textBuffer.push_back('\0');
      block->lines.emplace_back(error);
      break;
    }

    chunkOffset = newChunkOffset;
  }

  // Special case for empty chunk data - produce a single empty line
  if (data.empty())
  {
    if (!block)
    {
      block = std::make_shared<FormattedBlock>();
      block->textBuffer.reserve(1);
      block->lines.reserve(1);
      blocks.push_back(block);
    }
    LineDescriptor descriptor{}; // All fields default to zero/false
    descriptor.isEndOfFile = chunk.isLastChunk;
    block->lines.emplace_back(descriptor);
    block->textBuffer.push_back('\0'); // Null-terminate the empty line
  }

  // Mark the last line as end of file
  if (block && !block->lines.empty())
  {
    block->lines.back().isEndOfFile = chunk.isLastChunk;
  }

  return blocks;
}

size_t PlainTextFormatter::formatLine(const std::vector<uint8_t>& data,
                                      size_t position,
                                      LineDescriptor& descriptor,
                                      std::string& textBuffer)
{
  const size_t originalSize{textBuffer.size()};
  size_t maximumSize{textBuffer.capacity()};

  if (maximumSize < originalSize + 2)
  {
    // No space left in buffer
    descriptor.isTruncated = true;
    return position;
  }

  // Reserve space for null terminator
  --maximumSize;

  // Check if wrapping is enabled (either autowrap or wrap)
  auto charMax{_settings.autoWrap ? _settings.autoWidth : _settings.wrapEnabled ? _settings.wrapWidth : 0};
  unsigned charCount{0};

  while (position < data.size())
  {
    // Check for line terminators
    if (data[position] == '\n' || data[position] == '\r')
    {
      break;
    }

    // Check wrap condition before adding next character
    if (charMax != 0 && charMax <= charCount)
    {
      descriptor.isWrapped = true;
      break;
    }

    // Handle UTF-8 sequences and printable characters
    if (size_t utf8len{fview::utf8Length(data, position)}; 1 < utf8len)
    {
      if (maximumSize < textBuffer.size() + utf8len)
      {
        descriptor.isTruncated = true;
        break;
      }
      // Add the complete multibyte sequence
      for (; utf8len != 0; --utf8len)
      {
        textBuffer.push_back(static_cast<char>(data[position++]));
      }
      // Increment character count (multibyte sequence = 1 character)
      ++charCount;
    }
    else if (data[position] == '\t' && 0 < _settings.tabWidth)
    {
      const unsigned spaces{_settings.tabWidth - (charCount % _settings.tabWidth)};
      // Only wrap before a tab when the line already has content; a tab that
      // opens a wrapped continuation line must expand in place.
      if (charMax != 0 && 0 < charCount && charMax <= charCount + spaces)
      {
        descriptor.isWrapped = true;
        break;
      }
      if (maximumSize < textBuffer.size() + spaces)
      {
        descriptor.isTruncated = true;
        break;
      }
      for (unsigned idx{0}; idx < spaces; ++idx)
      {
        textBuffer.push_back(' ');
      }
      ++position;
      charCount += spaces;
    }
    else if (maximumSize < textBuffer.size() + 1)
    {
      // All following cases want to add a single byte to the output buffer
      descriptor.isTruncated = true;
      break;
    }
    else
    {
      // Printable chars or single-byte invalid sequences
      textBuffer.push_back(fview::toDisplayChar(data[position]));
      ++position;
      ++charCount;
    }
  }

  // Return new position in data buffer after processing the line
  return position;
}

//=============================================================================
// Formatter settings handling
//=============================================================================

FormatterOptions PlainTextFormatter::getOptions() const
{
  using namespace fview::optionNames;

  FormatterOptions options;
  options[AUTOWRAP] = _settings.autoWrap ? "true" : "false";
  options[WRAP] = _settings.wrapEnabled ? "true" : "false";
  options[WIDTH] = std::to_string(_settings.wrapWidth);
  options[TAB_WIDTH] = std::to_string(_settings.tabWidth);
  options[ENCODING] = _settings.encoding;

  // Do NOT include runtime-injected options (those starting with '*')
  return options;
}

void PlainTextFormatter::setOptions(const FormatterOptions& options)
{
  using namespace fview;
  using namespace fview::optionNames;

  auto autowrapName{splitOptionName(AUTOWRAP).first};
  auto autowidthName{splitOptionName(AUTOWIDTH).first};
  auto wrapName{splitOptionName(WRAP).first};
  auto widthName{splitOptionName(WIDTH).first};
  auto tabWidthName{splitOptionName(TAB_WIDTH).first};
  auto encodingName{splitOptionName(ENCODING).first};

  for (const auto& [key, value] : options)
  {
    auto [name, type] = splitOptionName(key);

    if (name == autowrapName)
    {
      _settings.autoWrap = convert(value, _settings.autoWrap);
    }
    else if (name == autowidthName)
    {
      // 0 is not clamped: it means the window has not been measured yet, and charMax 0
      // below means no wrap until it has. Clamped to 1, it wrapped after every character.
      _settings.autoWidth = convert(value, _settings.autoWidth);
    }
    else if (name == wrapName)
    {
      _settings.wrapEnabled = convert(value, _settings.wrapEnabled);
    }
    else if (name == widthName)
    {
      _settings.wrapWidth = std::max(1U, convert(value, _settings.wrapWidth));
    }
    else if (name == tabWidthName)
    {
      _settings.tabWidth = std::clamp(convert(value, _settings.tabWidth), 0U, 64U);
    }
    else if (name == encodingName)
    {
      _settings.encoding = value;
    }
  }
}

}
