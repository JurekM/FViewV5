#include "SearchController.h"

#include <algorithm>
#include <cstdint>

std::vector<fview::MatchHighlight>
SearchController::makeHighlights(const fview::LineCacheT<char>& cache) const
{
  std::vector<fview::MatchHighlight> highlights{};

  const std::string& queryUtf8{query()};
  if (queryUtf8.empty())
  {
    return highlights;
  }

  const QString qtQuery{QString::fromUtf8(queryUtf8.data(), static_cast<qsizetype>(queryUtf8.size()))};
  const Qt::CaseSensitivity sensitivity{caseSensitive() ? Qt::CaseSensitive : Qt::CaseInsensitive};
  const auto& active{activeMatch()};

  for (auto iter{cache.begin()}; iter != cache.end(); ++iter)
  {
    const auto line{*iter};
    // An error line stands for bytes that could not be read. Find skips it, so a highlight
    // there would mark text F3 never lands on.
    if (line.empty() || line.information.isErrorMessage)
    {
      continue;
    }

    const QString lineText{QString::fromUtf8(line.text.data(),
                                             static_cast<qsizetype>(line.text.size()))};

    // The active match's precomputed UTF-16 offset lines up with QString space
    size_t activeMatchStart{static_cast<size_t>(-1)};
    if (active.has_value() && active->lineOffset == line.information.fileOffset)
    {
      activeMatchStart = active->wcharStart;
    }

    // Find all occurrences of the query in this line
    qsizetype pos{lineText.indexOf(qtQuery, 0, sensitivity)};
    while (pos != -1)
    {
      const bool isActive{static_cast<size_t>(pos) == activeMatchStart};
      highlights.push_back({.lineOffset = line.information.fileOffset,
                            .wcharStart = static_cast<size_t>(pos),
                            .wcharLength = static_cast<size_t>(qtQuery.size()),
                            .isActive = isActive});
      pos = lineText.indexOf(qtQuery, pos + std::max<qsizetype>(qtQuery.size(), 1), sensitivity);
    }
  }

  return highlights;
}
