#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <vector>
#include "StyleColor.h"
#include "StyleComposer.h"
#include "StyleModel.h"

using namespace fview::style;

namespace
{

/// A surface with unambiguous primaries, so a blend is obvious in the assertion.
Surface testSurface()
{
  Surface surface;
  styleFor(surface, ElementId::Text)        = ElementStyle{.foreground = "#000000", .background = "#FFFFFF", .bold = false, .italic = false};
  styleFor(surface, ElementId::Error)       = ElementStyle{.foreground = "#FF0000", .background = "#FFCCCC", .bold = true,  .italic = false};
  styleFor(surface, ElementId::Bookmark)    = ElementStyle{.foreground = "#000000", .background = "#0000FF", .bold = false, .italic = false};
  styleFor(surface, ElementId::SearchMatch) = ElementStyle{.foreground = "#000000", .background = "#00FF00", .bold = false, .italic = true };
  // The active match must differ from the others in background, or a per-run test
  // cannot tell the two apart. Adding it here is inert for every compose() test above:
  // a layer only folds in when its bit is set, and none of them set this one.
  styleFor(surface, ElementId::SearchMatchActive) =
    ElementStyle{.foreground = "#000000", .background = "#FFFF00", .bold = false, .italic = false};
  // Strengths need no setup: every background strength defaults to 1, every text strength to
  // 0, so each overlay replaces the background and leaves the ink alone.
  return surface;
}

}  // namespace

TEST(StyleComposerTests, NoStatesResolvesToTheTextElement)
{
  const ResolvedStyle resolved{compose(testSurface(), StateSet{})};
  EXPECT_EQ(formatHexColor(resolved.foreground), "#000000");
  EXPECT_EQ(formatHexColor(resolved.background), "#FFFFFF");
  EXPECT_FALSE(resolved.bold);
  EXPECT_FALSE(resolved.italic);
}

TEST(StyleComposerTests, SingleStateAtFullAlphaTakesItsColours)
{
  const ResolvedStyle resolved{compose(testSurface(), stateSet({ElementId::Bookmark}))};
  EXPECT_EQ(formatHexColor(resolved.background), "#0000FF");
}

TEST(StyleComposerTests, ALineTypeTakesItsInkAndBackgroundOpaque)
{
  // An error line is what the line IS, not a tint over it: its colours replace the base.
  // composeRaw(), because compose() would then darken the red (#FF0000 on #FFCCCC is a 2.81
  // contrast ratio, under the 4.5 floor) and this test is about composition, not that rescue.
  const ResolvedStyle raw{composeRaw(testSurface(), stateSet({ElementId::Error}))};
  EXPECT_EQ(formatHexColor(raw.foreground), "#FF0000");
  EXPECT_EQ(formatHexColor(raw.background), "#FFCCCC");

  const ResolvedStyle drawn{compose(testSurface(), stateSet({ElementId::Error}))};
  EXPECT_EQ(formatHexColor(drawn.foreground), "#BF0000");
}

TEST(StyleComposerTests, ForegroundBlendsByTheTextStrength)
{
  // No other test reads .foreground after an overlay -- the rest check .background. A bug that
  // blended the background twice and never touched the ink would pass without this.
  Surface surface{testSurface()};
  styleFor(surface, ElementId::Bookmark).foreground = "#FF0000";
  const ResolvedStyle untouched{composeRaw(surface, stateSet({ElementId::Bookmark}))};
  EXPECT_EQ(formatHexColor(untouched.foreground), "#000000");

  textAlphaFor(surface.layers, ElementId::Bookmark) = 0.5F;
  const ResolvedStyle half{composeRaw(surface, stateSet({ElementId::Bookmark}))};
  EXPECT_EQ(formatHexColor(half.foreground), "#800000");
}

TEST(StyleComposerTests, AnOverlayLeavesTheInkAloneByDefault)
{
  // The safe default: an error line stays red whatever is laid
  // over it, because no overlay touches the text colour unless a scheme asks it to.
  Surface surface{testSurface()};
  styleFor(surface, ElementId::Bookmark).foreground = "#00FF00";
  const StateSet everything{stateSet({ElementId::Error, ElementId::Bookmark, ElementId::CurrentLine,
                                      ElementId::SearchMatch})};
  EXPECT_EQ(formatHexColor(composeRaw(surface, everything).foreground), "#FF0000");
}

TEST(StyleComposerTests, ATranslucentBookmarkTintsAnErrorLineInsteadOfReplacingIt)
{
  // Red on pink stays: at half strength the bookmark's blue tints the pink
  // rather than covering it, which one shared alpha could not do without also dragging the ink.
  Surface surface{testSurface()};
  backgroundAlphaFor(surface.layers, ElementId::Bookmark) = 0.5F;
  const ResolvedStyle both{composeRaw(surface, stateSet({ElementId::Error, ElementId::Bookmark}))};
  EXPECT_EQ(formatHexColor(both.background), formatHexColor(blendOver(toRgb("#FFCCCC"), toRgb("#0000FF"), 0.5F)));
  EXPECT_EQ(formatHexColor(both.foreground), "#FF0000");
}

TEST(StyleComposerTests, ZeroStrengthLeavesTheBaseUntouched)
{
  Surface surface{testSurface()};
  backgroundAlphaFor(surface.layers, ElementId::Bookmark) = 0.0F;
  const ResolvedStyle resolved{compose(surface, stateSet({ElementId::Bookmark}))};
  EXPECT_EQ(formatHexColor(resolved.background), "#FFFFFF");
}

TEST(StyleComposerTests, TheActiveMatchIsNotTintedByTheCurrentLine)
{
  // After F3 the active match always IS the current line. The old configurable order shipped
  // with the current line on top, so every active match was muddied; the fixed order puts the
  // line overlays under the spans.
  Surface surface{testSurface()};
  styleFor(surface, ElementId::CurrentLine).background = "#FF00FF";
  backgroundAlphaFor(surface.layers, ElementId::CurrentLine) = 0.5F;
  const ResolvedStyle activeOnly{compose(surface, stateSet({ElementId::SearchMatchActive}))};
  const ResolvedStyle activeOnCurrent{compose(surface, stateSet({ElementId::SearchMatchActive,
                                                                 ElementId::CurrentLine}))};
  EXPECT_EQ(formatHexColor(activeOnCurrent.background), formatHexColor(activeOnly.background));
}

TEST(StyleComposerTests, PartialStrengthHidesNoLayerCompletely)
{
  // A bookmarked line that also holds a search match must still show the bookmark. Bookmark
  // (strength 1, blue #0000FF) replaces the text background; SearchMatch (strength 0.5, green
  // #00FF00) then blends half its green into that blue, landing on teal #008080 -- a value only
  // reachable if both contributed, so this proves presence, not just difference.
  Surface surface{testSurface()};
  backgroundAlphaFor(surface.layers, ElementId::SearchMatch) = 0.5F;
  const ResolvedStyle both{compose(surface, stateSet({ElementId::Bookmark,
                                                      ElementId::SearchMatch}))};
  const ResolvedStyle bookmarkOnly{compose(surface, stateSet({ElementId::Bookmark}))};
  const ResolvedStyle searchMatchOnly{compose(surface, stateSet({ElementId::SearchMatch}))};
  EXPECT_EQ(formatHexColor(both.background), "#008080");
  EXPECT_NE(formatHexColor(both.background), formatHexColor(bookmarkOnly.background));
  EXPECT_NE(formatHexColor(both.background), formatHexColor(searchMatchOnly.background));
}

TEST(StyleComposerTests, BoldAndItalicAreOrOfActiveStates)
{
  const ResolvedStyle resolved{compose(testSurface(), stateSet({ElementId::Error,
                                                                ElementId::SearchMatch}))};
  EXPECT_TRUE(resolved.bold);    // from error
  EXPECT_TRUE(resolved.italic);  // from the search match
}

TEST(StyleComposerTests, OnlyOneLineTypeApplies)
{
  // Error and incomplete are mutually exclusive in practice. Should both arrive, the first
  // listed (error) wins outright rather than the two mixing into a colour neither has.
  Surface surface{testSurface()};
  styleFor(surface, ElementId::Incomplete) = ElementStyle{.foreground = "#0000FF", .background = "#EEEEEE",
                                                          .bold = false, .italic = false};
  const ResolvedStyle both{composeRaw(surface, stateSet({ElementId::Error, ElementId::Incomplete}))};
  EXPECT_EQ(formatHexColor(both.background), "#FFCCCC");
  EXPECT_EQ(formatHexColor(both.foreground), "#FF0000");
}

TEST(StyleComposerTests, DefaultConstructedSurfaceIsBlackOnWhite)
{
  // Was MissingTextElementFallsBackToDefaults. There is no missing-element case
  // left -- every slot exists -- but a default-constructed surface must still
  // compose to something legible rather than to zeroed colour strings.
  const Surface plain;
  const ResolvedStyle resolved{compose(plain, StateSet{})};
  EXPECT_EQ(formatHexColor(resolved.foreground), "#000000");
  EXPECT_EQ(formatHexColor(resolved.background), "#FFFFFF");
}

TEST(StyleComposerTests, EveryStateCombinationComposesDeterministically)
{
  // Exhaustive over all 2^7 subsets of the seven states, against the shipped
  // defaults. Composition is finite and deterministic, so this can be complete
  // rather than sampled — the point of moving it out of the renderers.
  const Appearance appearance{createDefaultAppearance()};
  constexpr std::array<ElementId, 7> ALL{ElementId::Error, ElementId::Incomplete,
                                         ElementId::Title, ElementId::Bookmark,
                                         ElementId::SearchMatch, ElementId::SearchMatchActive,
                                         ElementId::CurrentLine};
  for (unsigned mask{0}; mask < (1U << ALL.size()); ++mask)
  {
    StateSet active;
    for (size_t bit{0}; bit < ALL.size(); ++bit)
    {
      if ((mask & (1U << bit)) != 0U)
      {
        active.set(static_cast<size_t>(ALL[bit]));
      }
    }
    // Calling a pure function twice with identical arguments proves little by
    // itself; the value of this half of the test is the sweep — an exhaustive
    // no-crash, self-consistency check across all 128 state combinations, not
    // a proof of any named determinism property beyond what purity already gives.
    const ResolvedStyle first{compose(appearance.display.body, active)};
    const ResolvedStyle second{compose(appearance.display.body, active)};
    EXPECT_EQ(formatHexColor(first.background), formatHexColor(second.background))
      << "mask " << mask;
    // compose() enforces this floor internally (see enforceContrast() in
    // StyleColor.cpp, wired in at the end of compose()) — this is a genuine
    // guarantee of the fold, not an incidental property of the shipped default
    // palette. A failure here points at the fold or the enforcement step itself.
    EXPECT_LE(4.5F, contrastRatio(first.foreground, first.background)) << "mask " << mask;
  }
}

TEST(StyleComposerTests, ComposeGuaranteesTheContrastFloor)
{
  Surface surface{testSurface()};
  // A foreground deliberately too close to the background to read.
  styleFor(surface, ElementId::Text) = ElementStyle{.foreground = "#FEFEFE", .background = "#FFFFFF", .bold = false, .italic = false};
  const ResolvedStyle resolved{compose(surface, StateSet{})};
  EXPECT_LE(4.5F, contrastRatio(resolved.foreground, resolved.background));
}

TEST(StyleComposerTests, GutterIsDerivedFromTheTextElement)
{
  const ElementStyle text{.foreground = "#000000", .background = "#FFFFFF", .bold = false, .italic = false};
  const ElementStyle gutter{deriveGutterStyle(text)};
  // Background shifts slightly toward the text colour; foreground pulls back
  // toward the background so the gutter reads as secondary.
  EXPECT_NE(gutter.background, text.background);
  EXPECT_NE(gutter.foreground, text.foreground);
  EXPECT_LT(relativeLuminance(toRgb(gutter.background)),
            relativeLuminance(toRgb(text.background)));
  EXPECT_LT(relativeLuminance(toRgb(text.foreground)),
            relativeLuminance(toRgb(gutter.foreground)));
}

TEST(StyleComposerTests, GutterDerivationFollowsADarkTheme)
{
  const ElementStyle darkText{.foreground = "#FFFFFF", .background = "#101010", .bold = false, .italic = false};
  const ElementStyle gutter{deriveGutterStyle(darkText)};
  // On a dark base the gutter must get lighter, not stay hardcoded light-grey.
  EXPECT_LT(relativeLuminance(toRgb(darkText.background)),
            relativeLuminance(toRgb(gutter.background)));

  // Direction alone does not discriminate: any hardcoded light grey is also
  // lighter than #101010, and a hardcoded fallback is precisely the bug this
  // derivation exists to remove (Windows shipped #F2F2F2, Linux Qt::lightGray,
  // and they disagreed whenever a settings file lacked a gutter element). Pin
  // the magnitude too — the gutter must stay near its dark base, not jump to a
  // light literal, whose luminance would be around 0.88.
  EXPECT_LT(relativeLuminance(toRgb(gutter.background)), 0.1F);

  // The dark-theme foreground was untested: it must fade down from white
  // toward the dark background, not stay at the text colour.
  EXPECT_LT(relativeLuminance(toRgb(gutter.foreground)),
            relativeLuminance(toRgb(darkText.foreground)));
}

TEST(StyleComposerTests, GutterIsNeverBoldOrItalic)
{
  const ElementStyle gutter{deriveGutterStyle(ElementStyle{.foreground = "#000000", .background = "#FFFFFF", .bold = true, .italic = true})};
  EXPECT_FALSE(gutter.bold);
  EXPECT_FALSE(gutter.italic);
}

TEST(StyleComposerTests, DeadZoneIsDerivedFromTheTextBackground)
{
  const ElementStyle text{.foreground = "#000000", .background = "#FFFFFF", .bold = false, .italic = false};
  const ElementStyle dead{deriveDeadZoneStyle(text)};
  // Shifted toward mid-grey, so on a light base it darkens.
  EXPECT_NE(dead.background, text.background);
  EXPECT_LT(relativeLuminance(toRgb(dead.background)),
            relativeLuminance(toRgb(text.background)));
}

TEST(StyleComposerTests, DeadZoneFollowsADarkTheme)
{
  const ElementStyle darkText{.foreground = "#FFFFFF", .background = "#101010", .bold = false, .italic = false};
  const ElementStyle dead{deriveDeadZoneStyle(darkText)};
  // On a dark base it must lighten, not stay a hardcoded grey — the same
  // divergent-literal bug deriveGutterStyle() exists to prevent.
  EXPECT_LT(relativeLuminance(toRgb(darkText.background)),
            relativeLuminance(toRgb(dead.background)));
  // Magnitude too: a hardcoded mid-grey would also be lighter than #101010.
  EXPECT_LT(relativeLuminance(toRgb(dead.background)), 0.3F);
}

TEST(StyleComposerTests, LineWithNoSpansYieldsOneRun)
{
  const std::vector<StyleRun> runs{composeRuns(testSurface(), StateSet{}, {}, 40)};
  ASSERT_EQ(runs.size(), 1U);
  EXPECT_EQ(runs[0].start, 0U);
  EXPECT_EQ(runs[0].length, 40U);
}

TEST(StyleComposerTests, AMatchInTheMiddleSplitsTheLineIntoThreeRuns)
{
  const std::vector<MatchSpan> spans{{.start = 10, .length = 5, .isActive = false}};
  const std::vector<StyleRun> runs{composeRuns(testSurface(), StateSet{}, spans, 40)};
  ASSERT_EQ(runs.size(), 3U);
  EXPECT_EQ(runs[0].start, 0U);   EXPECT_EQ(runs[0].length, 10U);
  EXPECT_EQ(runs[1].start, 10U);  EXPECT_EQ(runs[1].length, 5U);
  EXPECT_EQ(runs[2].start, 15U);  EXPECT_EQ(runs[2].length, 25U);
  // Only the middle run carries the match styling.
  EXPECT_NE(formatHexColor(runs[1].style.background),
            formatHexColor(runs[0].style.background));
  EXPECT_EQ(formatHexColor(runs[0].style.background),
            formatHexColor(runs[2].style.background));
}

TEST(StyleComposerTests, LineStatesApplyToEveryRun)
{
  // A bookmarked line with a match: every run carries the bookmark tint, and the
  // match run carries both. This is the property that makes per-segment composition
  // correct rather than merely different from per-line.
  const std::vector<MatchSpan> spans{{.start = 10, .length = 5, .isActive = false}};
  const StateSet bookmarked{stateSet({ElementId::Bookmark})};
  const std::vector<StyleRun> runs{composeRuns(testSurface(), bookmarked, spans, 40)};
  const ResolvedStyle bookmarkOnly{compose(testSurface(), bookmarked)};
  ASSERT_EQ(runs.size(), 3U);
  EXPECT_EQ(formatHexColor(runs[0].style.background),
            formatHexColor(bookmarkOnly.background));
  EXPECT_NE(formatHexColor(runs[1].style.background),
            formatHexColor(bookmarkOnly.background));
}

TEST(StyleComposerTests, EachRunReportsTheStatesItWasComposedFrom)
{
  // A renderer that keys resources by StateSet (the Win32 brush table) needs the run's
  // states, not just its colours -- and recomputing which spans cover a run is exactly
  // the duplicated logic composeRuns() exists to prevent.
  const std::vector<MatchSpan> spans{{.start = 10, .length = 5, .isActive = false}};
  const StateSet bookmarked{stateSet({ElementId::Bookmark})};
  const std::vector<StyleRun> runs{composeRuns(testSurface(), bookmarked, spans, 40)};
  ASSERT_EQ(runs.size(), 3U);
  EXPECT_EQ(runs[0].states, bookmarked);
  EXPECT_EQ(runs[1].states, stateSet({ElementId::Bookmark, ElementId::SearchMatch}));
  EXPECT_EQ(runs[2].states, bookmarked);
  // And the states must be the ones that produced the colours, not a parallel guess.
  EXPECT_EQ(formatHexColor(compose(testSurface(), runs[1].states).background),
            formatHexColor(runs[1].style.background));
}

TEST(StyleComposerTests, TheActiveMatchDiffersFromTheOthers)
{
  const std::vector<MatchSpan> spans{{.start = 5, .length = 3, .isActive = false}, {.start = 20, .length = 3, .isActive = true}};
  const std::vector<StyleRun> runs{composeRuns(testSurface(), StateSet{}, spans, 40)};
  const auto other{std::find_if(runs.begin(), runs.end(),
                                [](const StyleRun& run) { return run.start == 5U; })};
  const auto active{std::find_if(runs.begin(), runs.end(),
                                 [](const StyleRun& run) { return run.start == 20U; })};
  ASSERT_NE(other, runs.end());
  ASSERT_NE(active, runs.end());
  EXPECT_NE(formatHexColor(other->style.background),
            formatHexColor(active->style.background));
}

TEST(StyleComposerTests, ASelectionSplitsTheLineAndSetsItsOwnBit)
{
  const std::vector<StyleRun> runs{composeRuns(testSurface(), StateSet{}, {}, 10, SelectionSpan{.start = 3, .length = 4})};
  ASSERT_EQ(runs.size(), 3U);
  EXPECT_EQ(runs[1].start, 3U);
  EXPECT_EQ(runs[1].length, 4U);
  EXPECT_TRUE(runs[1].states.test(static_cast<size_t>(ElementId::Selection)));
  EXPECT_FALSE(runs[0].states.test(static_cast<size_t>(ElementId::Selection)));
}

TEST(StyleComposerTests, ASelectionOverAMatchKeepsBothBits)
{
  // Unlike two matches, a selection and a match do overlap: a selected match is both.
  const std::vector<MatchSpan> spans{MatchSpan{.start = 2, .length = 4, .isActive = true}};
  const std::vector<StyleRun> runs{composeRuns(testSurface(), StateSet{}, spans, 8, SelectionSpan{.start = 0, .length = 8})};
  const auto both{std::find_if(runs.begin(), runs.end(), [](const StyleRun& run) { return run.start == 2U; })};
  ASSERT_NE(both, runs.end());
  EXPECT_TRUE(both->states.test(static_cast<size_t>(ElementId::Selection)));
  EXPECT_TRUE(both->states.test(static_cast<size_t>(ElementId::SearchMatchActive)));
}

TEST(StyleComposerTests, ASelectionPastTheLineEndIsClamped)
{
  const std::vector<StyleRun> runs{composeRuns(testSurface(), StateSet{}, {}, 5, SelectionSpan{.start = 3, .length = 100})};
  ASSERT_EQ(runs.size(), 2U);
  EXPECT_EQ(runs[1].start + runs[1].length, 5U);
  const std::vector<StyleRun> beyond{composeRuns(testSurface(), StateSet{}, {}, 5, SelectionSpan{.start = 9, .length = 2})};
  EXPECT_EQ(beyond.size(), 1U);
}
