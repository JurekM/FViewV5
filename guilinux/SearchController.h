// SearchController.h
// Qt-side incremental-search state. The find/wrap/status policy
// (findNext/findPrev/bookmarkAll/cancel/computeNextFrom/computePrevBefore/
// etc.) used to be a hand-maintained verbatim duplicate of
// guiwin32/ContentSearchController.cpp; it now derives from
// fview::ContentSearchControllerT<char> (common/ContentSearchControllerT.h),
// the same compiled code the Windows GUI shares via
// ContentSearchControllerT<wchar_t> — no more copy to keep in sync by hand.
//
// Only two things stay Qt-specific here, same as before:
// - getStatus(): QString convenience wrapper over the base's UTF-8 std::string.
// - makeHighlights(): must produce UTF-16 code-unit positions via QString so
//   they line up with SearchMatch::wcharStart and the paint's charWidth math
//   (see ContentSearchControllerT.h for why this was never shared).

#pragma once

#include <vector>

#include <QString>

#include <ContentSearchControllerT.h>  // common
#include <LineCache.h>
#include <ScrollModel.h>               // fview::MatchHighlight

class SearchController : public fview::ContentSearchControllerT<char>
{
public:
  /// Status text for the FindBar label, as QString (base returns UTF-8 std::string)
  [[nodiscard]] QString getStatus() const
  {
    const std::string status{fview::ContentSearchControllerT<char>::getStatus()};
    return QString::fromUtf8(status.data(), static_cast<qsizetype>(status.size()));
  }

  /// Build per-line match highlights for every cached line (render pass).
  /// Positions are UTF-16 code units (QString space), matching both
  /// SearchMatch::wcharStart and the paint's charWidth multiplication.
  [[nodiscard]] std::vector<fview::MatchHighlight>
  makeHighlights(const fview::LineCacheT<char>& cache) const;
};
