#include "StyleCheck.h"

#include <array>

#include "StyleComposer.h"

namespace fview::style
{

namespace
{

constexpr std::array<Vision, 4> VISIONS{Vision::Normal, Vision::Protanopia, Vision::Deuteranopia,
                                        Vision::Tritanopia};

[[nodiscard]] StateSet with(StateSet states, ElementId element)
{
  states.set(static_cast<size_t>(element));
  return states;
}

[[nodiscard]] bool has(const StateSet& states, ElementId element)
{
  return states.test(static_cast<size_t>(element));
}

/// Plain, error and incomplete: the line types, mutually exclusive.
[[nodiscard]] std::array<StateSet, 3> lineTypes()
{
  return {StateSet{}, stateSet({ElementId::Error}), stateSet({ElementId::Incomplete})};
}

/// The overlays a line can carry, line states and spans together: bookmarked or not, current
/// or not, and a span. Without matches (an error line), the span is none or the selection.
[[nodiscard]] std::vector<StateSet> overlaySets(bool allowMatches)
{
  std::vector<StateSet> spans{StateSet{}, stateSet({ElementId::Selection})};
  if (allowMatches)
  {
    for (const ElementId match : {ElementId::SearchMatch, ElementId::SearchMatchActive})
    {
      spans.push_back(stateSet({match}));
      spans.push_back(stateSet({match, ElementId::Selection}));
    }
  }

  std::vector<StateSet> sets{};
  for (const bool bookmarked : {false, true})
  {
    for (const bool current : {false, true})
    {
      for (StateSet span : spans)
      {
        if (bookmarked)
        {
          span = with(span, ElementId::Bookmark);
        }
        if (current)
        {
          span = with(span, ElementId::CurrentLine);
        }
        sets.push_back(span);
      }
    }
  }
  return sets;
}

/// The line contexts: a line type, bookmarked or not, current or not. No span.
[[nodiscard]] std::vector<StateSet> lineContexts()
{
  std::vector<StateSet> contexts{};
  for (const StateSet& lineType : lineTypes())
  {
    for (const bool bookmarked : {false, true})
    {
      for (const bool current : {false, true})
      {
        StateSet states{lineType};
        if (bookmarked)
        {
          states = with(states, ElementId::Bookmark);
        }
        if (current)
        {
          states = with(states, ElementId::CurrentLine);
        }
        contexts.push_back(states);
      }
    }
  }
  return contexts;
}

[[nodiscard]] std::vector<PairFinding> forVision(const std::vector<PairFinding>& findings, Vision vision)
{
  std::vector<PairFinding> found{};
  for (const PairFinding& finding : findings)
  {
    if (finding.vision == vision)
    {
      found.push_back(finding);
    }
  }
  return found;
}

/// The pairs closer than MIN_STATE_DISTANCE, under each vision, comparing what @p pick takes
/// from each side's composed style: the background, or the ink.
template <typename Pick>
void measurePairs(const Surface& surface, const std::vector<StatePair>& pairs, Pick pick,
                  std::vector<PairFinding>& findings)
{
  for (const StatePair& pair : pairs)
  {
    const RgbColor first{pick(composeRaw(surface, pair.first))};
    const RgbColor second{pick(composeRaw(surface, pair.second))};
    for (const Vision vision : VISIONS)
    {
      const float distance{deltaE(simulateVision(first, vision), simulateVision(second, vision))};
      if (distance < MIN_STATE_DISTANCE)
      {
        findings.push_back(PairFinding{.pair = pair, .vision = vision, .distance = distance});
      }
    }
  }
}

}  // namespace

std::vector<StateSet> reachableStates()
{
  std::vector<StateSet> reachable{};
  for (const StateSet& lineType : lineTypes())
  {
    // Find skips error lines, so no match is ever drawn on one.
    for (const StateSet& overlays : overlaySets(!has(lineType, ElementId::Error)))
    {
      reachable.push_back(lineType | overlays);
    }
  }
  return reachable;
}

std::vector<StatePair> mustDifferPairs()
{
  std::vector<StatePair> pairs{};
  for (const StateSet& context : lineContexts())
  {
    for (const ElementId lineState : {ElementId::Bookmark, ElementId::CurrentLine})
    {
      if (!has(context, lineState))
      {
        pairs.push_back(StatePair{.first = context, .second = with(context, lineState)});
      }
    }

    const StateSet selected{with(context, ElementId::Selection)};
    pairs.push_back(StatePair{.first = context, .second = selected});
    if (!has(context, ElementId::Error))
    {
      const StateSet match{with(context, ElementId::SearchMatch)};
      const StateSet active{with(context, ElementId::SearchMatchActive)};
      const StateSet selectedMatch{with(match, ElementId::Selection)};
      const StateSet selectedActive{with(active, ElementId::Selection)};
      pairs.push_back(StatePair{.first = context, .second = match});
      pairs.push_back(StatePair{.first = context, .second = active});
      pairs.push_back(StatePair{.first = match, .second = active});
      pairs.push_back(StatePair{.first = match, .second = selectedMatch});
      pairs.push_back(StatePair{.first = active, .second = selectedActive});
      pairs.push_back(StatePair{.first = selected, .second = selectedMatch});
      pairs.push_back(StatePair{.first = selected, .second = selectedActive});
      pairs.push_back(StatePair{.first = selectedMatch, .second = selectedActive});
    }
  }
  return pairs;
}

std::vector<StatePair> inkDifferPairs()
{
  const std::array<StateSet, 3> types{lineTypes()};
  std::vector<StatePair> pairs{};
  for (size_t one{0}; one < types.size(); ++one)
  {
    for (size_t two{one + 1}; two < types.size(); ++two)
    {
      const bool bothTakeMatches{!has(types[one], ElementId::Error) && !has(types[two], ElementId::Error)};
      for (const StateSet& overlays : overlaySets(bothTakeMatches))
      {
        pairs.push_back(StatePair{.first = types[one] | overlays, .second = types[two] | overlays});
      }
    }
  }
  return pairs;
}

std::string describe(const StateSet& states)
{
  std::string text{};
  for (size_t index{0}; index < ELEMENT_COUNT; ++index)
  {
    if (states.test(index))
    {
      text += text.empty() ? "" : "+";
      text += nameOf(static_cast<ElementId>(index));
    }
  }
  return text.empty() ? "text" : text;
}

std::vector<PairFinding> SchemeReport::pairsFor(Vision vision) const
{
  return forVision(pairs, vision);
}

std::vector<PairFinding> SchemeReport::inksFor(Vision vision) const
{
  return forVision(inks, vision);
}

SchemeReport checkScheme(const Surface& surface)
{
  SchemeReport report{};

  for (const StateSet& states : reachableStates())
  {
    const ResolvedStyle style{composeRaw(surface, states)};
    if (const float ratio{contrastRatio(style.foreground, style.background)}; ratio < MIN_TEXT_CONTRAST)
    {
      report.contrast.push_back(ContrastFinding{.states = states, .ratio = ratio});
    }
  }

  measurePairs(surface, mustDifferPairs(), [](const ResolvedStyle& style) { return style.background; },
               report.pairs);
  measurePairs(surface, inkDifferPairs(), [](const ResolvedStyle& style) { return style.foreground; },
               report.inks);

  // The title band sits above the first body line, which is often the current one.
  const RgbColor title{composeRaw(surface, stateSet({ElementId::Title})).background};
  const RgbColor text{composeRaw(surface, StateSet{}).background};
  const RgbColor current{composeRaw(surface, stateSet({ElementId::CurrentLine})).background};
  if (const float distance{deltaE(title, text)}; distance < MIN_STATE_DISTANCE)
  {
    report.regions.push_back(RegionFinding{.against = "text", .distance = distance});
  }
  if (const float distance{deltaE(title, current)}; distance < MIN_STATE_DISTANCE)
  {
    report.regions.push_back(RegionFinding{.against = "currentLine", .distance = distance});
  }
  return report;
}

}  // namespace fview::style
