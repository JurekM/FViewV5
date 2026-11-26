#include "StyleComposer.h"

#include <algorithm>
#include <utility>

#include "StyleColor.h"

namespace fview::style
{

namespace
{

constexpr size_t MATCH_BIT{static_cast<size_t>(ElementId::SearchMatch)};
constexpr size_t ACTIVE_MATCH_BIT{static_cast<size_t>(ElementId::SearchMatchActive)};

/// @brief Stamp one span's state onto the per-character map.
/// @details An active span clears the inactive bit as it goes, so where two spans
///          overlap the active one wins whatever order the caller supplied them in.
void applySpan(std::vector<StateSet>& perCharacter, const MatchSpan& span)
{
  if (perCharacter.size() <= span.start)
  {
    return;
  }
  // Clamped this way round rather than as start + length, which can wrap.
  const size_t available{perCharacter.size() - span.start};
  const size_t end{span.start + std::min(span.length, available)};
  for (size_t index{span.start}; index < end; ++index)
  {
    if (span.isActive)
    {
      perCharacter[index].reset(MATCH_BIT);
    }
    perCharacter[index].set(span.isActive ? ACTIVE_MATCH_BIT : MATCH_BIT);
  }
}

}  // namespace

ResolvedStyle composeRaw(const Surface& surface, const StateSet& active)
{
  const ElementStyle& text{styleFor(surface, ElementId::Text)};

  RgbColor foreground{toRgb(text.foreground)};
  RgbColor background{toRgb(text.background)};
  bool bold{text.bold};
  bool italic{text.italic};

  // 1. What the line IS, drawn opaque over the base: an error or incomplete line, or the
  //    title band. They are mutually exclusive in practice; should two arrive, the first
  //    listed wins rather than the two mixing into a colour neither has.
  for (const ElementId lineType : {ElementId::Error, ElementId::Incomplete, ElementId::Title})
  {
    if (active.test(static_cast<size_t>(lineType)))
    {
      const ElementStyle& style{styleFor(surface, lineType)};
      foreground = toRgb(style.foreground);
      background = toRgb(style.background);
      bold   = bold || style.bold;
      italic = italic || style.italic;
      break;
    }
  }

  // 2. What is laid over it, in the fixed order, each by its own two strengths.
  for (const ElementId overlay : OVERLAY_ORDER)
  {
    if (active.test(static_cast<size_t>(overlay)))
    {
      const ElementStyle& style{styleFor(surface, overlay)};
      foreground = blendOver(foreground, toRgb(style.foreground), textAlphaFor(surface.layers, overlay));
      background = blendOver(background, toRgb(style.background), backgroundAlphaFor(surface.layers, overlay));
      bold   = bold || style.bold;
      italic = italic || style.italic;
    }
  }

  return ResolvedStyle{.foreground = foreground, .background = background, .bold = bold, .italic = italic};
}

ResolvedStyle compose(const Surface& surface, const StateSet& active)
{
  ResolvedStyle resolved{composeRaw(surface, active)};
  resolved.foreground = enforceContrast(resolved.foreground, resolved.background);
  return resolved;
}

ElementStyle deriveGutterStyle(const ElementStyle& text)
{
  constexpr float BACKGROUND_SHIFT{0.06F};  // toward the text colour
  constexpr float FOREGROUND_FADE{0.45F};   // back toward the background
  const RgbColor textForeground{toRgb(text.foreground)};
  const RgbColor textBackground{toRgb(text.background)};
  return ElementStyle{
    .foreground = formatHexColor(blendOver(textForeground, textBackground, FOREGROUND_FADE)),
    .background = formatHexColor(blendOver(textBackground, textForeground, BACKGROUND_SHIFT)),
    .bold = false,
    .italic = false};
}

std::vector<StyleRun> composeRuns(const Surface& surface, StateSet lineStates,
                                  const std::vector<MatchSpan>& spans, size_t lineLength,
                                  SelectionSpan selection)
{
  if (lineLength == 0)
  {
    return {};
  }

  std::vector<StateSet> perCharacter(lineLength, lineStates);
  // Inactive spans first, then active ones, so the result does not depend on the
  // order the caller happened to collect them in.
  for (const MatchSpan& span : spans)
  {
    if (!span.isActive)
    {
      applySpan(perCharacter, span);
    }
  }
  for (const MatchSpan& span : spans)
  {
    if (span.isActive)
    {
      applySpan(perCharacter, span);
    }
  }
  // Clamped the same way applySpan() is: start first, so start + length cannot wrap.
  if (selection.start < lineLength)
  {
    const size_t end{selection.start + std::min(selection.length, lineLength - selection.start)};
    for (size_t index{selection.start}; index < end; ++index)
    {
      perCharacter[index].set(static_cast<size_t>(ElementId::Selection));
    }
  }

  // Compose once per distinct state set rather than once per run: a line of many
  // matches alternates between two or three sets, however many runs it splits into.
  // A linear scan beats a map at this size -- ELEMENT_COUNT bits, a handful of entries.
  std::vector<std::pair<unsigned long, ResolvedStyle>> cache;
  const auto composeCached{[&surface, &cache](const StateSet& states)
  {
    const unsigned long key{states.to_ulong()};
    const auto found{std::find_if(cache.begin(), cache.end(),
                                  [key](const auto& entry) { return entry.first == key; })};
    if (found != cache.end())
    {
      return found->second;
    }
    cache.emplace_back(key, compose(surface, states));
    return cache.back().second;
  }};

  std::vector<StyleRun> runs;
  size_t runStart{0};
  for (size_t index{1}; index <= lineLength; ++index)
  {
    if (index < lineLength && perCharacter[index] == perCharacter[runStart])
    {
      continue;
    }
    runs.push_back(StyleRun{.start = runStart, .length = index - runStart, .style = composeCached(perCharacter[runStart]),
                            .states = perCharacter[runStart]});
    runStart = index;
  }
  return runs;
}

ElementStyle deriveDeadZoneStyle(const ElementStyle& text)
{
  constexpr float         GREY_SHIFT{0.30F};  // toward mid-grey, matching the retired literals
  constexpr unsigned char MID{128};
  const RgbColor          background{toRgb(text.background)};
  const RgbColor          grey{.red = MID, .green = MID, .blue = MID};
  return ElementStyle{.foreground = text.foreground, .background = formatHexColor(blendOver(background, grey, GREY_SHIFT)),
                      .bold = false, .italic = false};
}

}  // namespace fview::style
