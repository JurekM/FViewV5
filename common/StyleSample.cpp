#include "StyleSample.h"

#include <array>

#include "PrintStyle.h"
#include "StyleColor.h"
#include "StyleComposer.h"

namespace fview
{

namespace
{

/// One row of the table: what it shows and the states that make it show it. Dialog data, in
/// importance order: the combinations that happen every day first (F3 leaves the active match
/// on the current line, F2 leaves the current line on a bookmark), the rare ones last, where a
/// large font cuts them off.
///
/// Plain rows come as a short block at the top and between the states:
/// daily use is almost only plain lines, and a tint is judged against plain neighbours, which
/// one plain row could not give every state. More plain rows close each table, so a preview fills its panel with what a page mostly is.
struct RowSpec
{
  const char* description{nullptr};
  bool error{false};
  bool incomplete{false};
  bool bookmark{false};
  bool current{false};
  bool match{false};
  bool active{false};
  bool selected{false};
};

constexpr std::array<RowSpec, 19> DISPLAY_ROWS{{
  {.description = "plain"},
  {.description = "plain"},
  {.description = "bookmark", .bookmark = true},
  {.description = "plain"},
  {.description = "current", .current = true},
  {.description = "bookmark current", .bookmark = true, .current = true},
  {.description = "plain"},
  {.description = "match", .match = true},
  {.description = "current active", .current = true, .active = true},
  {.description = "plain"},
  {.description = "bookmark match", .bookmark = true, .match = true},
  {.description = "selected", .selected = true},
  {.description = "plain"},
  {.description = "error", .error = true},
  {.description = "error bookmark", .error = true, .bookmark = true},
  {.description = "plain"},
  {.description = "incomplete", .incomplete = true},
  {.description = "plain"},
  {.description = "plain"},
}};

/// Only what prints: paper has no match, current line or selection.
constexpr std::array<RowSpec, 16> PAGE_ROWS{{
  {.description = "plain"},
  {.description = "plain"},
  {.description = "bookmark", .bookmark = true},
  {.description = "plain"},
  {.description = "error", .error = true},
  {.description = "plain"},
  {.description = "incomplete", .incomplete = true},
  {.description = "plain"},
  {.description = "plain"},
  {.description = "plain"},
  {.description = "plain"},
  {.description = "plain"},
  {.description = "plain"},
  {.description = "plain"},
  {.description = "plain"},
  {.description = "plain"},
}};

/// The headings sit over the columns: "Text" and "Back" are each a seven-character hex column
/// plus its space, "Description" the rest. "Text" is the grid's own column name; "Back"
/// shortens "Background" to fit; "Description" is what the column holds.
constexpr const char* HEADER{"Text    Back    Description"};

[[nodiscard]] style::StateSet displayStates(const RowSpec& row)
{
  style::StateSet states{};
  const auto set{[&states](bool enabled, style::ElementId element)
                 {
                   if (enabled)
                   {
                     states.set(static_cast<size_t>(element));
                   }
                 }};
  set(row.error, style::ElementId::Error);
  set(row.incomplete, style::ElementId::Incomplete);
  set(row.bookmark, style::ElementId::Bookmark);
  set(row.current, style::ElementId::CurrentLine);
  set(row.match, style::ElementId::SearchMatch);
  set(row.active, style::ElementId::SearchMatchActive);
  set(row.selected, style::ElementId::Selection);
  return states;
}

/// The colours the row is drawn with. On a span row these are the span's: the hex cells are
/// what the span covers, so the numbers describe the cells they sit in.
[[nodiscard]] std::string readout(const style::Surface& surface, SampleMedium medium, const RowSpec& row)
{
  if (medium == SampleMedium::Page)
  {
    LineInformation information{};
    information.isErrorMessage = row.error;
    information.isIncomplete = row.incomplete;
    const PrintRunStyle ink{pickPrintStyle(information, row.bookmark, surface)};
    // Page backgrounds are not painted: every row prints on the paper.
    return style::formatHexColor(ink.colour) + " #FFFFFF";
  }
  const style::ResolvedStyle drawn{style::compose(surface, displayStates(row))};
  return style::formatHexColor(drawn.foreground) + " " + style::formatHexColor(drawn.background);
}

[[nodiscard]] SampleLine sampleLine(const style::Surface& surface, SampleMedium medium, const RowSpec& row)
{
  SampleLine line{};
  line.text = readout(surface, medium, row) + " " + row.description;
  line.isError = row.error;
  line.isIncomplete = row.incomplete;
  line.isBookmarked = row.bookmark;
  line.isCurrentLine = row.current;
  line.isSearchMatch = row.match;
  line.isActiveSearchMatch = row.active;
  line.isSelected = row.selected;
  return line;
}

}  // namespace

SampleDocument sampleDocument(const style::Surface& surface, SampleMedium medium)
{
  SampleDocument document{};
  document.title = HEADER;
  document.values = sampleValues();
  if (medium == SampleMedium::Page)
  {
    for (const RowSpec& row : PAGE_ROWS)
    {
      document.lines.push_back(sampleLine(surface, medium, row));
    }
  }
  else
  {
    for (const RowSpec& row : DISPLAY_ROWS)
    {
      document.lines.push_back(sampleLine(surface, medium, row));
    }
  }
  return document;
}

const PlaceholderValues& sampleValues()
{
  // The date is deliberately, unmistakably historical: a plausible-looking recent date reads
  // as real and makes the reader wonder why it is wrong. This one
  // nobody mistakes for their clock.
  static const PlaceholderValues VALUES{.filePath = "/var/log/parking-status.txt",
                                        .fileName = "parking-status.txt", .directory = "/var/log",
                                        .date = "1969-07-20", .time = "20:17", .page = 42,
                                        .totalPages = 128};
  return VALUES;
}

std::vector<SampleLineOffsets> sampleLineOffsets(const SampleDocument& document)
{
  std::vector<SampleLineOffsets> offsets{};
  offsets.reserve(document.lines.size());

  uint64_t cursor{0};
  for (const SampleLine& line : document.lines)
  {
    // +1 for the newline the sample does not store but a real file would have. The value
    // only has to be self-consistent: nothing reads these bytes, but the renderer compares
    // offsets, and lines that all began at 0 would be indistinguishable to it.
    const uint64_t span{static_cast<uint64_t>(line.text.size()) + 1};
    offsets.push_back(SampleLineOffsets{.fileOffset = cursor, .nextOffset = cursor + span});
    cursor += span;
  }
  return offsets;
}

FormattedBlockPtr sampleBlock(const SampleDocument& document)
{
  auto block{std::make_shared<FormattedBlock>()};
  const std::vector<SampleLineOffsets> offsets{sampleLineOffsets(document)};

  for (size_t index{0}; index < document.lines.size(); ++index)
  {
    const std::string& text{document.lines[index].text};

    LineDescriptor descriptor{};
    descriptor.fileOffset     = offsets[index].fileOffset;
    descriptor.fileBytes      = static_cast<size_t>(offsets[index].nextOffset
                                                    - offsets[index].fileOffset);
    descriptor.bufferOffset   = block->textBuffer.size();
    descriptor.lineLength     = text.size();
    // The two states a preview cannot show any other way: the renderers read these off
    // LineInformation, not off SampleLine, so a preview that skipped them would leave the
    // Error and Incomplete elements permanently body-coloured.
    descriptor.isErrorMessage = document.lines[index].isError;
    descriptor.isIncomplete   = document.lines[index].isIncomplete;
    block->lines.push_back(descriptor);

    // Each line is nul-terminated in the buffer, matching what the formatters produce.
    block->textBuffer.append(text);
    block->textBuffer.push_back('\0');
  }
  return block;
}

}  // namespace fview
