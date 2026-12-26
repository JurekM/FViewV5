// FormattedDataWide.cpp
// Implementation of UTF-8 to UTF-16 conversion for GUI

#include "FormattedDataWide.h"
#include <windows.h>
#include "Helpers.h"

namespace fview
{

FormattedBlockWidePtr convertToWide(const FormattedBlockPtr& utf8Block)
{
  if (!utf8Block)
  {
    return nullptr;
  }

  auto wideBlock{std::make_shared<FormattedBlockWide>()};

  // Reserve space for lines
  wideBlock->lines.reserve(utf8Block->lines.size());
  wideBlock->textBuffer.reserve(utf8Block->textBuffer.size());

  // Convert entire text buffer from UTF-8 to UTF-16
  // We need to track buffer positions as we convert line by line
  size_t wideBufferOffset{0};

  for (const auto& utf8LineDesc : utf8Block->lines)
  {
    // Get the UTF-8 line text using the backend's getLine method
    // This gives us a string_view into the UTF-8 buffer
    const auto utf8LineView{std::string_view{
      utf8Block->textBuffer.data() + utf8LineDesc.bufferOffset,
      utf8LineDesc.lineLength
    }};

    // Convert this line to UTF-16
    const std::wstring wideLine{m2w(utf8LineView)};

    // Create wide line descriptor
    LineDescriptorWide wideLineDesc{};
    wideLineDesc.fileOffset = utf8LineDesc.fileOffset;
    wideLineDesc.bufferOffset = wideBufferOffset;
    wideLineDesc.fileBytes = utf8LineDesc.fileBytes;
    wideLineDesc.lineLength = wideLine.length();  // Wide character count
    wideLineDesc.isTruncated = utf8LineDesc.isTruncated;
    wideLineDesc.isWrapped = utf8LineDesc.isWrapped;
    wideLineDesc.isIncomplete = utf8LineDesc.isIncomplete;
    wideLineDesc.isEndOfFile = utf8LineDesc.isEndOfFile;
    wideLineDesc.isErrorMessage = utf8LineDesc.isErrorMessage;

    // Append wide line to buffer (with null terminator)
    wideBlock->textBuffer.append(wideLine);
    wideBlock->textBuffer.push_back(L'\0');

    // Update buffer offset for next line (skip null terminator)
    wideBufferOffset += wideLine.length() + 1;

    // Add descriptor
    wideBlock->lines.push_back(wideLineDesc);
  }

  return wideBlock;
}

}  // namespace fview
