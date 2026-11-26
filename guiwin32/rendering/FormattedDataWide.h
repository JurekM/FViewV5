// FormattedDataWide.h
// Windows GUI-specific aliases for formatted text display.
// The UTF-16 block/line types are instantiations of the shared templates in
// common/FormattedData.h — the former hand-maintained mirror structs are gone,
// so the UTF-8 and UTF-16 types can no longer drift apart.

#pragma once

#include <memory>
#include <vector>
#include "FormattedData.h"

namespace fview
{
/// @brief Line information for wide character (UTF-16) formatted lines
/// @details Identical to LineInformation from FormattedData.h - encoding-independent
using LineInformationWide = LineInformation;

/// @brief Line descriptor for UTF-16 formatted lines
/// @details Shared with the UTF-8 backend type. Note: bufferOffset and lineLength
/// are in wide characters (wchar_t count), NOT bytes!
using LineDescriptorWide = LineDescriptor;

/// @brief Formatted line with UTF-16 text (Windows GUI)
using FormattedLineWide = FormattedLineT<wchar_t>;

/// @brief Block of formatted lines with UTF-16 text (Windows GUI)
using FormattedBlockWide = FormattedBlockT<wchar_t>;

// Type aliases for memory management
using FormattedBlockWidePtr = std::shared_ptr<FormattedBlockWide>;
using FormattedBlockWideList = std::vector<FormattedBlockWidePtr>;

/// @brief Convert UTF-8 FormattedBlock to UTF-16 FormattedBlockWide
/// @param utf8Block Source block with UTF-8 text
/// @return New FormattedBlockWide with converted UTF-16 text
/// @details
/// Converts all text in the block from UTF-8 to UTF-16 using Windows API.
/// Preserves all line descriptors and metadata. This is the conversion
/// point between backend (UTF-8) and GUI (UTF-16).
FormattedBlockWidePtr convertToWide(const FormattedBlockPtr& utf8Block);
}  // namespace fview
