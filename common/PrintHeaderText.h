// PrintHeaderText.h
// Header and footer text for printing: placeholder expansion and the
// {LEFT}/{CENTER}/{RIGHT} section split. Pure string work, no platform types.

#pragma once

#include <string>

namespace fview
{

struct BandText;  // Settings.h

/// Values substituted into a header or footer template.
struct PlaceholderValues
{
  std::string filePath{};
  std::string fileName{};
  std::string directory{};
  std::string date{};
  std::string time{};
  int page{0};
  int totalPages{0};  ///< 0 = unknown; {pages} then expands to "?"
};

/// @brief Replace every {placeholder} in @p text. Unknown braces are left alone.
[[nodiscard]] std::string expandPlaceholders(const std::string& text,
                                             const PlaceholderValues& values);

/// The three horizontal zones of a header or footer line.
struct HeaderSections
{
  std::string left{};
  std::string center{};
  std::string right{};
};

/// @brief Split on {LEFT}/{CENTER}/{RIGHT} markers.
/// @details Text before any marker, or a string with no markers at all, is left-aligned
///          — matching the Win32 behaviour this mirrors.
[[nodiscard]] HeaderSections splitSections(const std::string& text);

/// @brief Whether a printed page would show {pages} -- a shown header or footer using it.
/// @details Counting pages walks the whole file before the first page prints, so a print
///          job counts only when this is true; otherwise the total stays unknown (0).
[[nodiscard]] bool needsPageCount(const BandText& header, const BandText& footer);

}  // namespace fview
