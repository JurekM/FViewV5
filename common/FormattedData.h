#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fview
{
/// @brief Byte range in a file
struct ByteRange
{
  uint64_t start{0};  // First byte of range (inclusive)
  uint64_t next{0};   // Next byte after range (exclusive)

  [[nodiscard]] bool empty() const
  {
    return start == next;
  }

  [[nodiscard]] bool valid() const
  {
    return start <= next;
  }
};

/// @brief Information about a formatted line
/// @details
/// This structure is returned to the caller when retrieving formatted lines.
struct LineInformation
{
  uint64_t fileOffset{};         // File location of line start
  size_t fileBytes{};            // File bytes formatted into this line
  bool isLastLine{};             // Last line in the block, if true
  bool isIncomplete{};           // The line is incomplete (no newline)
  bool isEndOfFile{};            // Last line in the file, if true
  bool isErrorMessage{};         // This is an error message, not a formatted line

  auto operator<=>(const LineInformation&) const = default;

  // The next file offset after this line
  [[nodiscard]] uint64_t nextOffset() const
  {
    return fileOffset + fileBytes;
  }

  [[nodiscard]] ByteRange range() const
  {
    return ByteRange{.start = fileOffset, .next = nextOffset()};
  }

  [[nodiscard]] bool empty() const
  {
    return *this == LineInformation{};
  }
};

/// @brief Descriptor for a single formatted line within a block (internal structure)
/// @details
/// This structure is only used internally by the Formatter and Manager classes,
/// and by the GUI's line cache. It is shared by the UTF-8 and UTF-16 block types:
/// bufferOffset and lineLength are in the character units of the owning block
/// (bytes for FormattedBlockT<char>, wide characters for FormattedBlockT<wchar_t>).
/// @note
/// The buffer used for formatting ends on an arbitrary offset. The last line may
/// end prematurily if this block is not at the end of the file. The isIncomplete flag
/// should be used to check for this condition and formatting should be re-requested
/// starting from the beginning of the incomplete line.
struct LineDescriptor
{
  uint64_t fileOffset{};         // File location of line start
  size_t bufferOffset{};         // Position of the start of this line in the buffer
  size_t fileBytes{};            // File bytes formatted into this line
  size_t lineLength{};           // The length of the formatted line in bytes(UTF-8) or wide chars(UTF-16)
  bool isTruncated{};            // The line is truncated (did not fit in the internal buffer)
  bool isWrapped{};              // The line continues in the next descriptor
  bool isIncomplete{};           // The line is incomplete (no newline in file)
  bool isEndOfFile{};            // End-of-file indicator
  bool isErrorMessage{};         // Error indicator

  // Sentinel used by search keys (see LineCache's bsearch compare)
  constexpr static size_t NOT_FOUND{0xFFFFFFFFFFFFFFFF};

  // The next file offset after this line
  [[nodiscard]] uint64_t nextOffset() const
  {
    return fileOffset + fileBytes;
  }

  // Byte range of this line in the original file
  [[nodiscard]] ByteRange range() const
  {
    return ByteRange{.start = fileOffset, .next = nextOffset()};
  }
};

/// @brief Information about a single formatted line
/// @details
/// This structure is returned to the caller when retrieving formatted lines.
/// The line must be used immediatly as it contains a string_view into the
/// FormattedBlockT's internal buffer. The line is only valid as long as the
/// FormattedBlockT is kept alive.
template <typename CharT>
struct FormattedLineT
{
  LineInformation information{};           // Information about the line
  std::basic_string_view<CharT> text{};    // View into FormattedBlockT's textBuffer

  [[nodiscard]] bool empty() const
  {
    return text.empty() && information.empty();
  }
};

/// @brief A block of formatted lines (internal structure)
/// @details
/// This structure contains a block of formatted lines. The lines are stored
/// in a single contiguous text buffer for efficiency, and the LineDescriptor
/// structures point into this buffer. The caller can retrieve individual lines
/// using the getLine() method.
///
/// One template, two instantiations: the backend works in UTF-8
/// (FormattedBlockT<char>, aliased to FormattedBlock), the Windows GUI in
/// UTF-16 (FormattedBlockT<wchar_t>, aliased to FormattedBlockWide in
/// guiwin32/rendering/FormattedDataWide.h). Both share LineDescriptor and
/// LineInformation, so all offset/stitching logic is encoding-agnostic.
template <typename CharT>
struct FormattedBlockT
{
  std::vector<LineDescriptor> lines{};      // Descriptors pointing into textBuffer
  std::basic_string<CharT> textBuffer{};    // Single large buffer for all line text

  [[nodiscard]] ByteRange range() const
  {
    return
    {
      .start = lines.empty() ? 0ULL : lines.front().fileOffset,
      .next = lines.empty() ? 0ULL : lines.back().nextOffset()
    };
  }

  /// @brief Build a FormattedLineT from a descriptor (no bounds check on the index;
  /// the buffer range is verified)
  [[nodiscard]] FormattedLineT<CharT> makeLine(const LineDescriptor &desc) const
  {
    FormattedLineT<CharT> line{};
    if (textBuffer.size() < desc.bufferOffset + desc.lineLength)
    {
      line = errorLine(pick("[ERROR: Internal buffer overrun]",
                            L"[ERROR: Internal buffer overrun]"));
    }
    else
    {
      line.information.fileOffset = desc.fileOffset;
      line.information.fileBytes = desc.fileBytes;
      line.information.isIncomplete = desc.isIncomplete;
      line.information.isEndOfFile = desc.isEndOfFile;
      line.information.isErrorMessage = desc.isErrorMessage;
      line.text = std::basic_string_view<CharT>{textBuffer.data() + desc.bufferOffset, desc.lineLength};
    }
    return line;
  }

  /// @brief Retrieve a specific formatted line from the block
  /// @param lineIndex Index of the line to retrieve (0-based)
  /// @return FormattedLineT structure with line text and metadata
  /// @note The returned FormattedLineT contains a string_view into the internal
  /// textBuffer. The caller must use the line before the FormattedBlockT is
  /// destroyed or modified.
  /// @note For the caller's safety each line is nul-terminated even though
  /// it is not strictly necessary. This protects the caller from hard-to-detect
  /// bugs. The extra nul-terminator is not included in the lineLength field.
  [[nodiscard]] FormattedLineT<CharT> getLine(size_t lineIndex) const
  {
    FormattedLineT<CharT> line{};
    if (lines.size() <= lineIndex)
    {
      line = errorLine(pick("[ERROR: Invalid line index]",
                            L"[ERROR: Invalid line index]"));
    }
    else
    {
      line = makeLine(lines[lineIndex]);
      line.information.isLastLine = lineIndex == lines.size() - 1;
    }

    return line;
  }

  /// @brief The last line of the block, or an empty line if the block has none
  [[nodiscard]] FormattedLineT<CharT> lastLine() const
  {
    return lines.empty() ? FormattedLineT<CharT>{} : getLine(lines.size() - 1);
  }

  /// @brief Convenience function to create a formatted line containing an error message
  /// @details
  /// Pay attention to the lifetime of the message string. The intention is to use static
  /// strings or string literals.
  /// @param message Error message text. Must have a lifetime longer than the returned line.
  /// @return FormattedLineT structure with error message
  static FormattedLineT<CharT> errorLine(const std::basic_string_view<CharT> message)
  {
    FormattedLineT<CharT> line{};
    line.information.isErrorMessage = true;
    line.text = message;
    return line;
  }

  /// @brief Convenience function to create a formatted block containing an error message
  /// @details
  /// This function creates a FormattedBlockT containing a single line with the
  /// specified error message. The line is marked as an error message in the metadata.
  /// @param message Error message text
  /// @param covers The file bytes the error stands for. Empty (the default) for an error
  /// with no place in the file; a failed read passes its error extent, so the line sits
  /// where the failure is and line-range logic — the cache, the chunk walk — treats it
  /// like any other line.
  /// @param isEndOfFile Whether nothing follows it: true when a failed read's extent
  /// reaches the end of the file.
  /// @return Shared pointer to the created FormattedBlockT
  static auto errorBlock(std::basic_string<CharT> message, ByteRange covers = {},
                         bool isEndOfFile = false)
  {
    auto block{std::make_shared<FormattedBlockT<CharT>>()};
    // Ensure the message is nul-terminated
    block->textBuffer = std::move(message) + CharT{'\0'};

    LineDescriptor lineDesc{};
    lineDesc.fileOffset = covers.start;
    lineDesc.fileBytes = covers.valid() ? static_cast<size_t>(covers.next - covers.start) : 0;
    lineDesc.bufferOffset = 0;
    lineDesc.lineLength = block->textBuffer.length() - 1; // Exclude null terminator
    lineDesc.isEndOfFile = isEndOfFile;
    lineDesc.isErrorMessage = true;

    block->lines.push_back(lineDesc);
    return block;
  }

private:
  /// @brief Select the CharT flavor of a string literal (only char and wchar_t
  /// instantiations exist)
  static constexpr std::basic_string_view<CharT> pick(std::string_view narrow,
                                                      std::wstring_view wide)
  {
    if constexpr (std::is_same_v<CharT, char>)
    {
      return narrow;
    }
    else
    {
      return wide;
    }
  }
};

// UTF-8 aliases: the backend's native types
using FormattedLine = FormattedLineT<char>;
using FormattedBlock = FormattedBlockT<char>;

// Type aliases for memory management
using FormattedBlockPtr = std::shared_ptr<FormattedBlock>;
using FormattedBlockList = std::vector<FormattedBlockPtr>;

}
