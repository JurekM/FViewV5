#include "PrintTestPage.h"

#include <algorithm>
#include <string_view>

namespace fview
{
namespace
{

/// Body text for the parts of the page that are not measuring anything. Its only job is to
/// give the boxes something realistic to sit beside — prose wraps and reads, so a clipped
/// right edge is obvious in a way a column of numbers is not.
constexpr std::string_view LOREM{
  "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor "
  "incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, quis nostrud "
  "exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat. Duis aute irure "
  "dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur. "
  "Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt "
  "mollit anim id est laborum. "};

constexpr size_t MINIMUM_NUMBER_DIGITS{3};
constexpr size_t LABEL_WIDTH{10};
constexpr size_t COLUMN_WIDTH{8};

/// Inches to two decimals without <cstdio>. Most callers pass small, non-negative margins,
/// but marginRowMm() below feeds it (requested - minimum), which goes negative whenever the
/// requested margin is tighter than the driver's unprintable border — a real, reachable case
/// (the default 0.25" right/bottom margin already undercuts many printers' floor), not a
/// contrived one. The sign is split off before rounding so a negative value produces a
/// correctly-formed "-0.15" rather than truncating through zero into a malformed "0.0-14".
[[nodiscard]] std::string twoDecimals(float value)
{
  const bool negative{value < 0.0F};
  const float magnitude{negative ? -value : value};
  // NOLINTNEXTLINE(bugprone-incorrect-roundings): a magnitude, never negative
  const int hundredths{static_cast<int>((magnitude * 100.0F) + 0.5F)};
  const int whole{hundredths / 100};
  const int fraction{hundredths % 100};
  return (negative ? "-" : "") + std::to_string(whole) + "."
         + (fraction < 10 ? "0" : "") + std::to_string(fraction);
}

/// @brief A device-pixel width as millimetres, for a legend that must be readable with a
///        ruler rather than a calculator.
[[nodiscard]] float millimetres(int pixels, int dpi)
{
  return 0 < dpi ? static_cast<float>(pixels) * 25.4F / static_cast<float>(dpi) : 0.0F;
}

[[nodiscard]] std::string padded(std::string text, size_t width)
{
  if (text.size() < width)
  {
    text.append(width - text.size(), ' ');
  }
  return text;
}

[[nodiscard]] std::string marginRow(const std::string& label, const Margins& margins)
{
  return padded(label, LABEL_WIDTH) + padded(twoDecimals(margins.left), COLUMN_WIDTH)
         + padded(twoDecimals(margins.top), COLUMN_WIDTH)
         + padded(twoDecimals(margins.right), COLUMN_WIDTH)
         + twoDecimals(margins.bottom);
}

/// @brief One row of (@p outer minus @p inner) per side, converted from inches to mm.
[[nodiscard]] std::string marginRowMm(const std::string& label, const Margins& outer,
                                      const Margins& inner)
{
  const Margins ring{.left = (outer.left - inner.left) * 25.4F,
                     .top = (outer.top - inner.top) * 25.4F,
                     .right = (outer.right - inner.right) * 25.4F,
                     .bottom = (outer.bottom - inner.bottom) * 25.4F};
  return marginRow(label, ring);
}

/// A ruler over ABSOLUTE columns 1..width: the tens digit every tenth column, a bar every
/// fifth, a dot elsewhere. Absolute, not relative to the text after the line number, so the
/// marks measure the printable width — which is the only width worth measuring.
[[nodiscard]] std::string rulerLine(size_t width)
{
  std::string ruler(width, '.');
  for (size_t column{1}; column <= width; ++column)
  {
    if (0 == column % 10)
    {
      ruler[column - 1] = static_cast<char>('0' + ((column / 10) % 10));
    }
    else if (0 == column % 5)
    {
      ruler[column - 1] = '|';
    }
  }
  return ruler;
}

/// "007 " — zero-padded to at least three digits, widening on its own past 999 so a long
/// page still aligns down its left edge.
[[nodiscard]] std::string lineNumber(int number, size_t digits)
{
  std::string text{std::to_string(number)};
  if (text.size() < digits)
  {
    text.insert(0, digits - text.size(), '0');
  }
  return text + ' ';
}

/// @brief @p count lines of lorem, greedy-wrapped at @p width, cycling the paragraph.
[[nodiscard]] std::vector<std::string> wrappedLorem(size_t width, size_t count)
{
  std::vector<std::string> lines{};
  if (0 == width)
  {
    lines.assign(count, std::string{});
    return lines;
  }

  std::string current{};
  size_t cursor{0};
  while (lines.size() < count)
  {
    while (cursor < LOREM.size() && ' ' == LOREM[cursor])
    {
      ++cursor;
    }
    if (LOREM.size() <= cursor)
    {
      cursor = 0;  // cycle: the paragraph is shorter than a long page
      continue;
    }

    const size_t end{std::min(LOREM.find(' ', cursor), LOREM.size())};
    const std::string word{LOREM.substr(cursor, end - cursor)};
    cursor = end;

    if (current.empty())
    {
      current = word.substr(0, width);
    }
    else if (current.size() + 1 + word.size() <= width)
    {
      current += ' ';
      current += word;
    }
    else
    {
      lines.push_back(current);
      current = word.substr(0, width);
    }
  }
  return lines;
}

}  // namespace

std::vector<std::string> testPageLegend(const TestPageFacts& facts)
{
  return {
    "FView print test page",
    "dashed box = driver minimum margins (unprintable border)",
    "solid box  = your print area; the ring between them is headroom",
    "",
    "resolution " + std::to_string(facts.dpi) + " dpi",
    "paper      " + std::to_string(facts.paperWidthPx) + " x "
      + std::to_string(facts.paperHeightPx) + " px",
    "print area " + std::to_string(facts.printWidthPx) + " x "
      + std::to_string(facts.printHeightPx) + " px",
    "",
    // "inches", not "margins in": the label is padded to LABEL_WIDTH and a label of exactly
    // that length gets no padding at all, so "margins in" ran straight into "left".
    padded("inches", LABEL_WIDTH) + padded("left", COLUMN_WIDTH)
      + padded("top", COLUMN_WIDTH) + padded("right", COLUMN_WIDTH) + "bottom",
    marginRow("requested", facts.requested),
    marginRow("minimum", facts.minimum),
    marginRow("effective", facts.effective),
    "",
    // The ring is the headroom, and it is the ONE geometric figure on this page measurable
    // between two printed lines. Every margin above has to be measured from the sheet edge,
    // which is the least reliable datum on the page: cut tolerance and finding a ruler's
    // zero against a torn edge both run to half a millimetre, and the boxes nearest that
    // edge are the ones where it matters most. Ink to ink has neither problem.
    "ring between the boxes, in mm — measure ink to ink, not from the paper edge",
    marginRowMm("ring mm", facts.requested, facts.minimum),
    "",
    "lines/page " + std::to_string(facts.linesPerPage) + "   chars/line "
      + std::to_string(facts.charsPerLine),
    "box line  " + std::to_string(facts.boxLinePixels) + " px = "
      + twoDecimals(millimetres(facts.boxLinePixels, facts.dpi)) + " mm",
    "rule line " + std::to_string(facts.ruleLinePixels) + " px = "
      + twoDecimals(millimetres(facts.ruleLinePixels, facts.dpi)) + " mm"};
}

std::vector<std::string> testPageBody(int charsPerLine, int linesPerPage,
                                      const std::vector<std::string>& legend,
                                      int reservedTailLines)
{
  if (charsPerLine <= 0 || linesPerPage <= 0)
  {
    return {};
  }

  const size_t width{static_cast<size_t>(charsPerLine)};
  const size_t rows{static_cast<size_t>(linesPerPage)};
  const size_t digits{
    std::max(MINIMUM_NUMBER_DIGITS, std::to_string(linesPerPage).size())};
  const size_t prefixWidth{digits + 1};
  const size_t textWidth{prefixWidth < width ? width - prefixWidth : 0};

  std::vector<std::string> text{wrappedLorem(textWidth, rows)};

  // Blank the reserved tail. The rows survive as numbered lines below; only their text goes,
  // so the platform has clear paper to draw into without the page losing a line of its count.
  const size_t reserved{
    std::min(rows, static_cast<size_t>(std::max(0, reservedTailLines)))};
  for (size_t index{rows - reserved}; index < rows; ++index)
  {
    text[index].clear();
  }

  // The legend sits in the vertical centre, out of reach of whatever goes wrong at the
  // edges — a clipped footer band or an over-tight top margin eats lines there first.
  // Never over line 1: the ruler is the width measurement and must survive.
  if (!legend.empty() && legend.size() + reserved < rows)
  {
    size_t start{(rows - reserved - legend.size()) / 2};
    start = std::min(start, rows - reserved - legend.size());
    start = std::max<size_t>(start, 1);
    if (start + legend.size() + reserved <= rows)
    {
      for (size_t index{0}; index < legend.size(); ++index)
      {
        text[start + index] = legend[index].substr(0, textWidth);
      }
    }
  }

  std::vector<std::string> lines{};
  lines.reserve(rows);
  for (size_t index{0}; index < rows; ++index)
  {
    lines.push_back(lineNumber(static_cast<int>(index) + 1, digits) + text[index]);
  }

  // Line 1 is the ruler, written over the absolute columns and then having its first
  // columns overwritten by its own line number — so column 5 of the page really is the
  // fifth printable column, number included.
  std::string ruler{rulerLine(width)};
  const std::string number{lineNumber(1, digits)};
  ruler.replace(0, std::min(number.size(), ruler.size()), number);
  lines[0] = ruler;

  return lines;
}

}  // namespace fview
