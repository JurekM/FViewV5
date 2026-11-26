#include "StringsFormatter.h"
#include "FormatterOptionsImpl.h"
#include "Utilities.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace fview
{

// ── File-scope constants ──────────────────────────────────────────────────────

namespace
{
  // Gaps of <= SHORT_GAP_MAX bytes render as dots; larger gaps get a placeholder.
  constexpr size_t SHORT_GAP_MAX = 20;
}

// ── Token types ───────────────────────────────────────────────────────────────

enum class TokenType { String, Gap };
enum class StrEncoding { Ascii, Utf8, Utf16LE };

struct Token
{
  TokenType   type{TokenType::Gap};
  StrEncoding encoding{StrEncoding::Ascii}; // meaningful for String tokens; used by assembleWrap (Task 5)
  bool        isNullTerm{false};            // Gap only: true = C-string null terminator
  std::string text;                         // UTF-8 display text; empty for Gap tokens
  uint64_t    fileOffset{};
  size_t      fileBytes{};
  int         charCount{};  // display character count
};

// ── Options ───────────────────────────────────────────────────────────────────

bool StringsFormatter::initialize(const ProcessingRequest& request)
{
  return request.formatType == "strings";
}

FormatterOptions StringsFormatter::getOptions() const
{
  using namespace fview::optionNames;
  FormatterOptions opts;
  opts[STRINGS_MIN_LENGTH] = std::to_string(_settings.minLength);
  opts[WRAP]  = _settings.wrap  ? "true" : "false";
  opts[WIDTH] = std::to_string(_settings.width);
  return opts;
}

void StringsFormatter::setOptions(const FormatterOptions& options)
{
  using namespace fview;
  using namespace fview::optionNames;

  auto minLengthName = splitOptionName(STRINGS_MIN_LENGTH).first;
  auto wrapName      = splitOptionName(WRAP).first;
  auto widthName     = splitOptionName(WIDTH).first;
  auto autowrapName  = splitOptionName(AUTOWRAP).first;
  auto autowidthName = splitOptionName(AUTOWIDTH).first;

  for (const auto& [key, value] : options)
  {
    auto [name, type] = splitOptionName(key);
    if (name == minLengthName)
    {
      _settings.minLength = std::max(MIN_LENGTH_FLOOR, convert(value, _settings.minLength));
    }
    else if (name == wrapName)
    {
      _settings.wrap = convert(value, _settings.wrap);
    }
    else if (name == widthName)
    {
      _settings.width = std::max(WIDTH_FLOOR, convert(value, _settings.width));
    }
    else if (name == autowrapName)
    {
      _settings.autowrap = convert(value, _settings.autowrap);
    }
    else if (name == autowidthName)
    {
      // 0 means the window has not been measured yet: kept as 0, which turns autowrap off
      // (isWrapActive()) instead of wrapping at the floor until the width arrives.
      const int width{convert(value, _settings.autowidth)};
      _settings.autowidth = width <= 0 ? 0 : std::max(WIDTH_FLOOR, width);
    }
  }
}

// ── Scanner helpers ───────────────────────────────────────────────────────────

namespace
{
bool isPrintable(uint8_t byte)
{
  return (0x20 <= byte && byte <= 0x7E) || byte == 0x09;
}

// ── Scanner ───────────────────────────────────────────────────────────────────

// Adds strBytes to the current gap accumulator.
// If the gap was empty, gapStart is set to strStart.
static void foldIntoGap(uint64_t strStart, size_t strBytes,
                        uint64_t& gapStart, size_t& gapBytes)
{
  if (gapBytes == 0)
  {
    gapStart = strStart;
  }
  gapBytes += strBytes;
}

static std::vector<Token> scanChunk(const std::vector<uint8_t>& data,
                                    uint64_t chunkFileOffset,
                                    int      minLength,
                                    bool     isLastChunk,
                                    size_t   threshold,
                                    bool&    outIsIncomplete)
{
  outIsIncomplete = false;
  std::vector<Token> tokens;

  uint64_t gapStart{chunkFileOffset};
  size_t   gapBytes{0};

  auto flushGap = [&]()
  {
    if (0 < gapBytes)
    {
      Token t;
      t.type       = TokenType::Gap;
      t.fileOffset = gapStart;
      t.fileBytes  = gapBytes;
      tokens.push_back(std::move(t));
      gapBytes = 0;
    }
  };

  size_t i{0};
  while (i < data.size())
  {
    const uint64_t filePos{chunkFileOffset + i};

    // ── Try UTF-16LE ─────────────────────────────────────────────────────────
    // Condition: even file offset, printable lo-byte, hi-byte == 0x00
    const bool tryUtf16 = (filePos % 2 == 0) && (i + 1 < data.size()) && isPrintable(data[i]) &&
                          (data[i + 1] == 0x00);
    if (tryUtf16)
    {
      const uint64_t strStart{filePos};
      size_t   strBytes{0};
      std::string strText;
      int charCount{0};
      const size_t savedI{i};

      while (i + 1 < data.size() && isPrintable(data[i]) && data[i + 1] == 0x00)
      {
        strText += fview::toDisplayChar(data[i]);
        strBytes += 2;
        ++charCount;
        i += 2;
        if (threshold < strBytes)
        {
          break;
        }
      }

      // For UTF-16LE, min-length is compared against charCount (display characters).
      if (minLength <= charCount)
      {
        flushGap();
        Token t;
        t.type       = TokenType::String;
        t.encoding   = StrEncoding::Utf16LE;
        t.text       = std::move(strText);
        t.fileOffset = strStart;
        t.fileBytes  = strBytes;
        t.charCount  = charCount;
        tokens.push_back(std::move(t));

        // Check for UTF-16LE null terminator: \x00\x00
        if (i + 1 < data.size() && data[i] == 0x00 && data[i + 1] == 0x00)
        {
          Token null;
          null.type        = TokenType::Gap;
          null.isNullTerm  = true;
          null.fileOffset  = chunkFileOffset + i;
          null.fileBytes   = 2;
          tokens.push_back(std::move(null));
          i += 2;
        }
      }
      else
      {
        // Too short: fold back into gap without flushing
        i = savedI;
        foldIntoGap(strStart, strBytes, gapStart, gapBytes);
        i += strBytes;
      }
      continue;
    }

    // ── Try UTF-8 multi-byte ─────────────────────────────────────────────────
    const size_t mbw{fview::utf8Length(data, i)};
    bool tryUtf8 = (2 <= mbw);
    if (tryUtf8)
    {
      for (size_t k = 1; k < mbw; ++k)
      {
        if (!fview::isUtf8Continuation(data[i + k]))
        {
          tryUtf8 = false;
          break;
        }
      }
    }

    if (tryUtf8)
    {
      const uint64_t strStart{filePos};
      size_t   strBytes{0};
      std::string strText;
      int charCount{0};

      // Consume a run of ASCII + valid UTF-8 multi-byte sequences
      while (i < data.size())
      {
        if (isPrintable(data[i]))
        {
          strText += fview::toDisplayChar(data[i]);
          ++strBytes;
          ++charCount;
          ++i;
        }
        else
        {
          const size_t w{fview::utf8Length(data, i)};
          if (w < 2)
          {
            // If this is a valid UTF-8 lead byte truncated at the chunk boundary,
            // absorb the remaining bytes into strBytes (without adding to strText)
            // so the token extends to data.size() and isIncomplete fires.
            // The Manager will re-read from the string start; the full sequence
            // will be available in the next read.
            const uint8_t byte{data[i]};
            if (!isLastChunk && 0xC2 <= byte && byte <= 0xF4)
            {
              strBytes += data.size() - i;
              i = data.size();
            }
            break;
          }
          bool valid{true};
          for (size_t k = 1; k < w; ++k)
          {
            if (!fview::isUtf8Continuation(data[i + k]))
            {
              valid = false;
              break;
            }
          }
          if (!valid)
          {
            break;
          }
          strText.append(reinterpret_cast<const char*>(&data[i]), w);
          strBytes += w;
          ++charCount;
          i += w;
        }
        if (threshold < strBytes)
        {
          break;
        }
      }

      if (minLength <= charCount)
      {
        flushGap();
        Token t;
        t.type       = TokenType::String;
        t.encoding   = StrEncoding::Utf8;
        t.text       = std::move(strText);
        t.fileOffset = strStart;
        t.fileBytes  = strBytes;
        t.charCount  = charCount;
        tokens.push_back(std::move(t));

        // Check for ASCII/UTF-8 null terminator
        if (i < data.size() && data[i] == 0x00)
        {
          Token null;
          null.type       = TokenType::Gap;
          null.isNullTerm = true;
          null.fileOffset = chunkFileOffset + i;
          null.fileBytes  = 1;
          tokens.push_back(std::move(null));
          ++i;
        }
      }
      else
      {
        foldIntoGap(strStart, strBytes, gapStart, gapBytes);
      }
      continue;
    }

    // ── ASCII single-byte run ─────────────────────────────────────────────────
    if (isPrintable(data[i]))
    {
      const uint64_t strStart{filePos};
      size_t   strBytes{0};
      std::string strText;
      int charCount{0};

      while (i < data.size() && isPrintable(data[i]))
      {
        strText += fview::toDisplayChar(data[i]);
        ++strBytes;
        ++charCount;
        ++i;
        if (threshold < strBytes)
        {
          break;
        }
      }

      if (minLength <= charCount)
      {
        flushGap();
        Token t;
        t.type       = TokenType::String;
        t.encoding   = StrEncoding::Ascii;
        t.text       = std::move(strText);
        t.fileOffset = strStart;
        t.fileBytes  = strBytes;
        t.charCount  = charCount;
        tokens.push_back(std::move(t));

        // Check for ASCII null terminator
        if (i < data.size() && data[i] == 0x00)
        {
          Token null;
          null.type       = TokenType::Gap;
          null.isNullTerm = true;
          null.fileOffset = chunkFileOffset + i;
          null.fileBytes  = 1;
          tokens.push_back(std::move(null));
          ++i;
        }
      }
      else
      {
        foldIntoGap(strStart, strBytes, gapStart, gapBytes);
      }
      continue;
    }

    // ── Binary byte ──────────────────────────────────────────────────────────
    if (gapBytes == 0)
    {
      gapStart = filePos;
    }
    ++gapBytes;
    ++i;
  }

  flushGap();

  // Determine isIncomplete: non-last chunk ending mid-string.
  // (Last chunks always finalize cleanly — no stitching needed.)
  if (!isLastChunk && !tokens.empty() && tokens.back().type == TokenType::String)
  {
    const auto& last{tokens.back()};
    if (last.fileOffset + last.fileBytes == chunkFileOffset + data.size() &&
        last.fileBytes <= threshold)
    {
      outIsIncomplete = true;
    }
  }

  return tokens;
}

// ── Gap display text ──────────────────────────────────────────────────────────

static std::string gapText(size_t fileBytes)
{
  if (fileBytes <= SHORT_GAP_MAX)
  {
    return std::string(fileBytes, '.');
  }
  return "[... " + std::to_string(fileBytes) + " bytes ...]";
}

// ── Line assembler: no-wrap mode ──────────────────────────────────────────────

static FormattedBlockList assembleNoWrap(const std::vector<Token>& tokens,
                                         bool isLastChunk,
                                         bool isIncomplete)
{
  auto block = std::make_shared<FormattedBlock>();
  std::string buf;
  size_t bufOffset{0};

  auto emitLine = [&](std::string_view text, uint64_t fileOffset, size_t fileBytes,
                      bool incomplete, bool eof)
  {
    std::string line{text};
    line += '\0';
    buf += line;

    LineDescriptor descriptor{};
    descriptor.fileOffset   = fileOffset;
    descriptor.fileBytes    = fileBytes;
    descriptor.bufferOffset = bufOffset;
    descriptor.lineLength   = line.size() - 1;
    descriptor.isIncomplete = incomplete;
    descriptor.isEndOfFile  = eof;
    block->lines.push_back(descriptor);
    bufOffset += line.size();
  };

  for (size_t ti = 0; ti < tokens.size(); ++ti)
  {
    const Token& tok{tokens[ti]};
    bool isLast{ti + 1 == tokens.size()};

    if (tok.type == TokenType::Gap)
    {
      // Standalone gap line
      const std::string text{gapText(tok.fileBytes)};
      emitLine(text, tok.fileOffset, tok.fileBytes, false,
               isLast && isLastChunk && !isIncomplete);
      continue;
    }

    // String token — peek at what follows
    std::string lineText{tok.text};
    size_t lineBytes{tok.fileBytes};
    bool   consumed{false};

    if (ti + 1 < tokens.size())
    {
      const Token& next{tokens[ti + 1]};
      if (next.type == TokenType::Gap)
      {
        if (next.isNullTerm)
        {
          // Silent drop: absorb null bytes into this line's fileBytes
          lineBytes += next.fileBytes;
          consumed = true;
        }
        else if (next.fileBytes <= SHORT_GAP_MAX)
        {
          // Trailing dots
          lineText  += std::string(next.fileBytes, '.');
          lineBytes += next.fileBytes;
          consumed = true;
        }
        // Large gap: leave it for its own line
      }
    }

    if (consumed)
    {
      ++ti;
      isLast = (ti + 1 == tokens.size());
    }

    const bool incomplete{isLast && isIncomplete};
    const bool eof{isLast && isLastChunk && !incomplete};
    emitLine(lineText, tok.fileOffset, lineBytes, incomplete, eof);
  }

  block->textBuffer = std::move(buf);
  return {block};
}

// ── Line assembler: wrap mode ─────────────────────────────────────────────────

static FormattedBlockList assembleWrap(const std::vector<Token>& tokens,
                                        int      wrapWidth,
                                        bool     isLastChunk,
                                        bool     isIncomplete,
                                        uint64_t incompleteOffset)
{
  auto block = std::make_shared<FormattedBlock>();
  std::string buf;
  size_t bufOffset{0};

  std::string lineText;
  uint64_t    lineFileOffset{0};
  size_t      lineFileBytes{0};
  bool        lineIsWrapped{false};
  bool        lineStarted{false};
  int         col{0};

  auto flushLine = [&](bool incomplete, bool eof)
  {
    const std::string stored{lineText + '\0'};
    buf += stored;

    LineDescriptor descriptor{};
    descriptor.fileOffset   = lineFileOffset;
    descriptor.fileBytes    = lineFileBytes;
    descriptor.bufferOffset = bufOffset;
    descriptor.lineLength   = stored.size() - 1;
    descriptor.isWrapped    = lineIsWrapped;
    descriptor.isIncomplete = incomplete;
    descriptor.isEndOfFile  = eof;
    block->lines.push_back(descriptor);

    bufOffset    += stored.size();
    lineText.clear();
    lineFileBytes = 0;
    col           = 0;
    lineIsWrapped = true;
    lineStarted   = false;
  };

  for (size_t ti = 0; ti < tokens.size(); ++ti)
  {
    const Token& tok{tokens[ti]};

    // Build display string for this token
    std::string display;
    const size_t displaySrcBytes{tok.fileBytes};

    if (tok.type == TokenType::String)
    {
      display = tok.text;
    }
    else
    {
      // Gap — always emit at least one dot in wrap mode (no silent drop)
      display = gapText(tok.fileBytes);
    }

    if (display.empty()) { continue; }

    // Push display chars into stream, breaking at wrapWidth.
    // Track fractional source byte allocation across wrap breaks.
    // Use size_t throughout to avoid narrowing-conversion clang-tidy warnings.
    const size_t displayLen{display.size()};
    // For string tokens, charCount is the number of source characters (≥1).
    // For gap tokens, charCount is 0; use displayLen so each display character
    // carries exactly displaySrcBytes/displayLen source bytes.
    const size_t tokenCharCount = (tok.type == TokenType::String)
        ? static_cast<size_t>((std::max)(1, tok.charCount))
        : (std::max)(size_t{1}, displayLen);
    size_t charsEmittedFromToken{0};
    // bytesAttributedSoFar tracks how many source bytes of this token have already
    // been assigned to completed lines, so each new line starts at the right offset.
    size_t bytesAttributedSoFar{0};

    for (size_t ci = 0; ci < displayLen; ++ci)
    {
      if (!lineStarted)
      {
        lineFileOffset = tok.fileOffset + bytesAttributedSoFar;
        lineStarted    = true;
      }

      if (col >= wrapWidth)
      {
        // Compute the exact next-line file offset using proportional allocation.
        const size_t nextBytesUsed{charsEmittedFromToken * displaySrcBytes / tokenCharCount};
        // Set lineFileBytes precisely so prevLine.fileOffset + prevLine.fileBytes
        // equals the next line's fileOffset (no integer-division gap).
        lineFileBytes = (tok.fileOffset + nextBytesUsed) - lineFileOffset;
        bytesAttributedSoFar = nextBytesUsed;
        flushLine(false, false);
        lineFileOffset = tok.fileOffset + bytesAttributedSoFar;
        lineStarted    = true;
      }

      lineText += display[ci];
      ++col;
      ++charsEmittedFromToken;

      // Allocate source bytes to this line proportionally
      const size_t newBytesUsed{charsEmittedFromToken * displaySrcBytes / tokenCharCount};
      const size_t prevBytesUsed{(charsEmittedFromToken - 1) * displaySrcBytes /
                                 tokenCharCount};
      lineFileBytes += (newBytesUsed - prevBytesUsed);
    }

    // Assign any integer-division remainder to close the gap: the sum of all
    // per-character deltas may fall short of displaySrcBytes by up to
    // (tokenCharCount - 1) bytes.  Add the leftover to the current line so
    // that the next token (or end-of-block) starts at the correct file offset.
    const size_t bytesAttributedTotal{charsEmittedFromToken * displaySrcBytes / tokenCharCount};
    if (bytesAttributedTotal < displaySrcBytes)
    {
      lineFileBytes += (displaySrcBytes - bytesAttributedTotal);
    }
  }

  // Flush last line
  if (!lineText.empty())
  {
    flushLine(isIncomplete, isLastChunk && !isIncomplete);
  }
  else if (block->lines.empty())
  {
    // Degenerate: no tokens produced any output — emit an empty line
    flushLine(false, isLastChunk);
  }

  if (isIncomplete && !block->lines.empty())
  {
    block->lines.back().fileOffset = incompleteOffset;
  }

  block->textBuffer = std::move(buf);
  return {block};
}
}  // namespace

// ── format() ─────────────────────────────────────────────────────────────────

FormattedBlockList StringsFormatter::format(const ChunkPtr& chunk)
{
  if (!chunk)
  {
    return {FormattedBlock::errorBlock("[ERROR: Null chunk provided]")};
  }
  if (chunk->descriptor.isError)
  {
    return readErrorBlocks(chunk->descriptor);
  }
  if (chunk->data.empty())
  {
    auto block = std::make_shared<FormattedBlock>();
    LineDescriptor descriptor{};
    descriptor.fileOffset  = chunk->descriptor.fileOffset;
    descriptor.fileBytes   = 0;
    descriptor.isEndOfFile = chunk->descriptor.isLastChunk;
    block->lines.push_back(descriptor);
    block->textBuffer = std::string(1, '\0');
    return {block};
  }

  const size_t threshold{hardWrapThreshold(chunk->descriptor.byteCount)};
  bool isIncomplete{false};

  auto tokens = scanChunk(chunk->data,
                          chunk->descriptor.fileOffset,
                          _settings.minLength,
                          chunk->descriptor.isLastChunk,
                          threshold,
                          isIncomplete);

  uint64_t incompleteOffset{0};
  if (isIncomplete && !tokens.empty())
  {
    incompleteOffset = tokens.back().fileOffset;
  }

  if (isWrapActive())
  {
    return assembleWrap(tokens,
                        effectiveWidth(),
                        chunk->descriptor.isLastChunk,
                        isIncomplete,
                        incompleteOffset);
  }
  return assembleNoWrap(tokens,
                        chunk->descriptor.isLastChunk,
                        isIncomplete);
}

} // namespace fview
