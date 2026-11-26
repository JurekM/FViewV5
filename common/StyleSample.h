// StyleSample.h — the document both settings previews render.
//
// One definition of the sample, so the Print tab's preview and the Display tab's cannot drift
// into showing different things. It holds no painting and no platform types: each preview
// hands these lines to the renderer it already owns — the print engine on the Print tab, the
// view's own renderLines() on the Display tab — so neither preview is a painter of its own.
//
// The sample is a table that describes itself. Each row reads
//
//     #24292F #CEE2F6 current
//
// the text colour and background the row is DRAWN with, then what the row shows. The title
// band is the table's header. The numbers are a readout of the surface passed in, so they
// change as colours are edited; everything else is fixed, and a hex number is always seven
// characters, so nothing moves when a value changes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "FormattedData.h"    // FormattedBlockPtr
#include "PrintHeaderText.h"  // PlaceholderValues
#include "StyleModel.h"       // style::Surface

namespace fview
{

/// Which medium a sample is for. The rows differ: paper has no match, current line or
/// selection, so its sample does not list rows that would print plain under their names.
enum class SampleMedium
{
  Display,
  Page,
};

/// Columns 0 to 14 of every row: the two hex numbers and the space between them,
/// "#RRGGBB #RRGGBB". A span row (a match, the active match, the selection) highlights exactly
/// these cells, so the numbers sit in the colours they describe while the description stays
/// on the line's own.
inline constexpr size_t SAMPLE_SPAN_COLUMNS{15};

/// One sample row and the states it carries. Line states hold across the row; the span states
/// cover the hex cells only.
struct SampleLine
{
  std::string text{};
  bool isError{false};
  bool isIncomplete{false};
  bool isBookmarked{false};
  bool isCurrentLine{false};
  bool isSearchMatch{false};
  bool isActiveSearchMatch{false};
  bool isSelected{false};
};

/// The whole sample: the header, the rows, and the values the header and footer expand
/// against. The user's own header and footer FORMAT strings are used — this supplies only
/// what they expand to, so the preview shows what was configured while staying reproducible.
struct SampleDocument
{
  std::string title{};
  std::vector<SampleLine> lines{};
  PlaceholderValues values{};
};

/// @brief The sample for @p medium, its numbers read from @p surface.
/// @details Display rows are composed as the view composes them (compose(), so the numbers
///          are what is drawn, after enforceContrast()); page rows as the print engine picks
///          their ink (pickPrintStyle()), on paper white. The rows come in importance order,
///          because a large font cuts the bottom ones first.
[[nodiscard]] SampleDocument sampleDocument(const style::Surface& surface, SampleMedium medium);

/// @brief The values the header and footer placeholders expand to in a preview.
/// @details Fixed, not today's date and not the open file: a preview that changed between
///          openings would make a settings change indistinguishable from a content change.
///          The page number is deliberately wide (42 of 128), so a footer that cannot fit its
///          own page counter shows that here rather than on paper.
[[nodiscard]] const PlaceholderValues& sampleValues();

/// One sample line's place in the fabricated file.
struct SampleLineOffsets
{
  uint64_t fileOffset{0};
  uint64_t nextOffset{0};
};

/// @brief Where each line of @p document landed, parallel to its lines.
[[nodiscard]] std::vector<SampleLineOffsets> sampleLineOffsets(const SampleDocument& document);

/// @brief @p document as a FormattedBlock, as though read from a file.
/// @details Offsets are fabricated but CONSISTENT — each line starts where the previous one
///          ended, counting its bytes plus one for a newline — because the renderer looks
///          lines up by offset, marks bookmarks by offset range, and matches highlights by
///          offset. A block with all-zero offsets would collapse every sample line onto one.
[[nodiscard]] FormattedBlockPtr sampleBlock(const SampleDocument& document);

}  // namespace fview
