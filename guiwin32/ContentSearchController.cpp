#include "ContentSearchController.h"
#include <TextConvert.h>  // common — portable UTF-8 ↔ wide conversion
#include "Utilities.h"
#include <algorithm>
#include <cwctype>

#if defined(min)
#undef min
#endif
#if defined(max)
#undef max
#endif

std::vector<fview::MatchHighlight> ContentSearchController::makeHighlights(const LineCache& cache) const
{
  std::vector<fview::MatchHighlight> highlights{};

  const std::string& queryUtf8{query()};
  if (!queryUtf8.empty())
  {
    // Prepare lowercased wide query for case-insensitive matching
    std::wstring wQuerySearch{fview::utf8ToWide(queryUtf8)};
    const bool searchCaseSensitive{caseSensitive()};
    if (!searchCaseSensitive)
    {
      for (auto& ch : wQuerySearch)
      {
        ch = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch)));
      }
    }

    const auto& active{activeMatch()};

    for (auto it{cache.begin()}; it != cache.end(); ++it)
    {
      const FormattedLineWide line{*it};
      // An error line stands for bytes that could not be read. Find skips it, so a highlight
      // there would mark text F3 never lands on.
      if (line.empty() || line.information.isErrorMessage)
      {
        continue;
      }

      // Build line text for searching (possibly lowercased)
      std::wstring lineText{line.text};
      if (!searchCaseSensitive)
      {
        for (auto& ch : lineText)
        {
          ch = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch)));
        }
      }

      // Compute the active match's wide-char start index for this line (if applicable).
      // fview::utf8ToWcharCount() clamps byteStart to the text's actual length, so a
      // stale match offset (e.g. captured before a wrap reflow shrank this line) can't
      // read past the end of narrowText the way a raw MultiByteToWideChar call could.
      size_t activeMatchWcharStart{std::wstring::npos};
      if (active.has_value() && active->lineOffset == line.information.fileOffset)
      {
        const std::string narrowText{fview::wideToUtf8(line.text)};
        activeMatchWcharStart = fview::utf8ToWcharCount(narrowText, active->byteStart);
      }

      // Find all occurrences of the query in this line
      size_t pos{lineText.find(wQuerySearch, 0)};
      while (pos != std::wstring::npos)
      {
        const bool isActive{pos == activeMatchWcharStart};
        highlights.push_back({.lineOffset = line.information.fileOffset, .wcharStart = pos,
                              .wcharLength = wQuerySearch.size(), .isActive = isActive});
        pos = lineText.find(wQuerySearch, pos + std::max(wQuerySearch.size(), size_t{1}));
      }
    }
  }

  return highlights;
}
