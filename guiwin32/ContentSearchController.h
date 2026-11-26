// ContentSearchController.h
// Windows GUI incremental-search controller. The find/wrap/status policy
// (findNext/findPrev/bookmarkAll/cancel/computeNextFrom/computePrevBefore/
// getStatus/etc.) lives in fview::ContentSearchControllerT<wchar_t>
// (common/ContentSearchControllerT.h) — the same compiled code the Qt GUI's
// SearchController shares via ContentSearchControllerT<char>. Only
// makeHighlights() stays here: it needs native wchar_t text and has no
// "keep verbatim" requirement (see ContentSearchControllerT.h for why).

#pragma once

#include <vector>

#include "rendering/LineCache.h"
#include <ContentSearchControllerT.h>  // common
#include <ScrollModel.h>               // common — fview::MatchHighlight

class ContentSearchController : public fview::ContentSearchControllerT<wchar_t>
{
public:
  /// @brief Build per-line match highlights for every cached line (render pass)
  [[nodiscard]] std::vector<fview::MatchHighlight> makeHighlights(const LineCache& cache) const;
};
