#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include "StyleCheck.h"
#include "StyleColor.h"
#include "StyleModel.h"

using namespace fview;
using namespace fview::style;

namespace
{

constexpr RgbColor BLACK{.red = 0, .green = 0, .blue = 0};
constexpr RgbColor WHITE{.red = 255, .green = 255, .blue = 255};
constexpr RgbColor MID_GREY{.red = 128, .green = 128, .blue = 128};

/// Two hand-made draft schemes, "cool" and "warm": the foreground-equals-ink workaround, the current line under the
/// matches, every alpha 1.0 but the current line's 0.25. Re-expressed in the two-strength
/// model they draw exactly what they drew: the order they chose is the fixed one, and with
/// every foreground equal to the ink a text strength of 0 changes nothing.
struct SchemeValues
{
  const char* ink{nullptr};
  const char* paper{nullptr};
  const char* current{nullptr};
  const char* bookmark{nullptr};
  const char* match{nullptr};
  const char* active{nullptr};
  const char* error{nullptr};
  const char* incompleteInk{nullptr};
  const char* title{nullptr};
};

Surface handMade(const SchemeValues& values)
{
  Surface surface{createDefaultAppearance().display.body};
  const auto element{[&values](const char* background, bool bold = false, bool italic = false,
                               const char* foreground = nullptr)
                     {
                       return ElementStyle{.foreground = foreground != nullptr ? foreground : values.ink,
                                           .background = background, .bold = bold, .italic = italic};
                     }};
  styleFor(surface, ElementId::Text)              = element(values.paper);
  styleFor(surface, ElementId::CurrentLine)       = element(values.current);
  styleFor(surface, ElementId::Bookmark)          = element(values.bookmark);
  styleFor(surface, ElementId::SearchMatch)       = element(values.match);
  styleFor(surface, ElementId::SearchMatchActive) = element(values.active);
  styleFor(surface, ElementId::Error)             = element(values.error, true);
  styleFor(surface, ElementId::Incomplete)        = element(values.paper, false, true, values.incompleteInk);
  styleFor(surface, ElementId::Title)             = element(values.title, true);
  surface.layers = LayerSpec{};
  backgroundAlphaFor(surface.layers, ElementId::CurrentLine) = 0.25F;
  // Both schemes predate selection as an element, so they take the shipped one: its colour
  // comes with the defaults this starts from, and its strength is restored here.
  backgroundAlphaFor(surface.layers, ElementId::Selection) =
    backgroundAlphaFor(createDefaultAppearance().display.body.layers, ElementId::Selection);
  return surface;
}

Surface cool()
{
  return handMade({.ink = "#24292F", .paper = "#FFFFFF", .current = "#3D8BD9",
                   .bookmark = "#C2F0C2", .match = "#F9EE8F", .active = "#E69F00",
                   .error = "#FFD9D2",
                   .incompleteInk = "#656D76", .title = "#E6E1F0"});
}

Surface warm()
{
  return handMade({.ink = "#3B2F2A", .paper = "#FFFBF2", .current = "#D9772B",
                   .bookmark = "#CFE6B0", .match = "#EEF08A", .active = "#E58A3A",
                   .error = "#F7C9C3",
                   .incompleteInk = "#6B5B4F", .title = "#E9DDF0"});
}

std::vector<std::string> describePairs(const std::vector<PairFinding>& findings)
{
  std::vector<std::string> described{};
  for (const PairFinding& finding : findings)
  {
    described.push_back(describe(finding.pair.first) + " vs " + describe(finding.pair.second));
  }
  std::sort(described.begin(), described.end());
  return described;
}

/// Every finding, one per line, for a failure message: what the check said, with its numbers.
std::string describeReport(const SchemeReport& report)
{
  std::string text{};
  for (const ContrastFinding& finding : report.contrast)
  {
    text += "  contrast " + describe(finding.states) + " " + std::to_string(finding.ratio) + '\n';
  }
  for (const PairFinding& finding : report.pairs)
  {
    text += "  vision " + std::to_string(static_cast<int>(finding.vision)) + " " + describe(finding.pair.first)
          + " vs " + describe(finding.pair.second) + " dE " + std::to_string(finding.distance) + '\n';
  }
  for (const PairFinding& finding : report.inks)
  {
    text += "  ink vision " + std::to_string(static_cast<int>(finding.vision)) + " " + describe(finding.pair.first)
          + " vs " + describe(finding.pair.second) + " dE " + std::to_string(finding.distance) + '\n';
  }
  for (const RegionFinding& finding : report.regions)
  {
    text += "  title vs " + finding.against + " dE " + std::to_string(finding.distance) + '\n';
  }
  return text;
}

}  // namespace

//=============================================================================
// The colour maths the check stands on
//=============================================================================

TEST(StyleCheckTests, LabOfWhiteAndBlackAreTheEnds)
{
  EXPECT_NEAR(toLab(WHITE).lightness, 100.0F, 0.05F);
  EXPECT_NEAR(toLab(WHITE).a, 0.0F, 0.05F);
  EXPECT_NEAR(toLab(WHITE).b, 0.0F, 0.05F);
  EXPECT_NEAR(toLab(BLACK).lightness, 0.0F, 0.05F);
}

TEST(StyleCheckTests, DeltaEOfBlackAndWhiteIsAHundred)
{
  EXPECT_NEAR(deltaE(BLACK, WHITE), 100.0F, 0.1F);
  EXPECT_NEAR(deltaE(MID_GREY, MID_GREY), 0.0F, 0.0001F);
}

TEST(StyleCheckTests, DeltaEOfAKnownPair)
{
  // Pure red against pure green, a textbook pair: L*a*b* gives about 170.
  EXPECT_NEAR(deltaE(RgbColor{255, 0, 0}, RgbColor{0, 255, 0}), 170.6F, 0.5F);
}

TEST(StyleCheckTests, GreysLookTheSameToEveryVision)
{
  for (const Vision vision : {Vision::Protanopia, Vision::Deuteranopia, Vision::Tritanopia})
  {
    for (const RgbColor grey : {BLACK, MID_GREY, WHITE})
    {
      EXPECT_LT(deltaE(simulateVision(grey, vision), grey), 1.5F)
        << "vision " << static_cast<int>(vision) << " moved grey " << int{grey.red};
    }
  }
}

TEST(StyleCheckTests, RedAndGreenConvergeForADeuteranope)
{
  // The defining property of the simulation: a pair far apart in normal vision lands close
  // together without green cones.
  const RgbColor red{.red = 200, .green = 60, .blue = 40};
  const RgbColor green{.red = 90, .green = 140, .blue = 40};
  EXPECT_LT(deltaE(simulateVision(red, Vision::Deuteranopia), simulateVision(green, Vision::Deuteranopia)),
            deltaE(red, green) / 2.0F);
}

//=============================================================================
// What counts
//=============================================================================

TEST(StyleCheckTests, TitleIsNeverInAReachableCombination)
{
  for (const StateSet& states : reachableStates())
  {
    EXPECT_FALSE(states.test(static_cast<size_t>(ElementId::Title))) << describe(states);
  }
}

TEST(StyleCheckTests, AnErrorLineNeverCarriesAMatch)
{
  for (const StateSet& states : reachableStates())
  {
    if (states.test(static_cast<size_t>(ElementId::Error)))
    {
      EXPECT_FALSE(states.test(static_cast<size_t>(ElementId::SearchMatch))) << describe(states);
      EXPECT_FALSE(states.test(static_cast<size_t>(ElementId::SearchMatchActive))) << describe(states);
    }
  }
}

TEST(StyleCheckTests, ReachableCombinationsAreCountedOnce)
{
  // Three line types x bookmark x current is twelve contexts. The eight that are not error
  // take six spans (none, match, active, and each of those selected); the four error ones
  // take two (none, selected): 48 + 8.
  const std::vector<StateSet> reachable{reachableStates()};
  EXPECT_EQ(reachable.size(), 56U);
  for (size_t one{0}; one < reachable.size(); ++one)
  {
    for (size_t two{one + 1}; two < reachable.size(); ++two)
    {
      EXPECT_NE(reachable[one], reachable[two]) << describe(reachable[one]);
    }
  }
}

TEST(StyleCheckTests, EveryPairIsReachableOnBothSides)
{
  const std::vector<StateSet> reachable{reachableStates()};
  const auto isReachable{[&reachable](const StateSet& states)
                         { return std::find(reachable.begin(), reachable.end(), states) != reachable.end(); }};
  const std::vector<StatePair> pairs{mustDifferPairs()};
  // Per context: the line states it lacks (12 in all), the selection (12), and for the eight
  // that take matches eight span pairs each (64).
  EXPECT_EQ(pairs.size(), 88U);
  for (const StatePair& pair : pairs)
  {
    EXPECT_TRUE(isReachable(pair.first)) << describe(pair.first);
    EXPECT_TRUE(isReachable(pair.second)) << describe(pair.second);
  }
}

TEST(StyleCheckTests, InkPairsCompareTwoLineTypesUnderTheSameOverlays)
{
  // Plain against incomplete under all 24 overlay sets; error against each of the others under
  // the 8 it can carry (no matches): 24 + 8 + 8.
  const std::vector<StateSet> reachable{reachableStates()};
  const std::vector<StatePair> pairs{inkDifferPairs()};
  EXPECT_EQ(pairs.size(), 40U);
  constexpr size_t LINE_TYPE_BITS{(1U << static_cast<size_t>(ElementId::Error))
                                  | (1U << static_cast<size_t>(ElementId::Incomplete))};
  for (const StatePair& pair : pairs)
  {
    EXPECT_NE(std::find(reachable.begin(), reachable.end(), pair.first), reachable.end()) << describe(pair.first);
    EXPECT_NE(std::find(reachable.begin(), reachable.end(), pair.second), reachable.end()) << describe(pair.second);
    const StateSet mask{LINE_TYPE_BITS};
    EXPECT_EQ(pair.first & ~mask, pair.second & ~mask) << "overlays differ: " << describe(pair.first)
                                                      << " vs " << describe(pair.second);
  }
}

TEST(StyleCheckTests, DescribeNamesTheStatesInOrder)
{
  EXPECT_EQ(describe(StateSet{}), "text");
  EXPECT_EQ(describe(stateSet({ElementId::CurrentLine, ElementId::Bookmark})), "bookmark+currentLine");
}

//=============================================================================
// Characterisation: what the model makes of the two hand-made drafts. Each
// failure is spelled out rather than counted, so a change to the model or to a scheme shows
// up as these changing. What they show was the work list for the retune that became the FView
// scheme; the drafts stay as they were made, as the record of what the check
// found. ("Cool" here is that draft, not a built-in: Winter is the cool built-in.)
//
// - Since the two-strength model an overlay leaves the ink alone, so an incomplete line keeps
//   its grey under a match or the current line, where the single alpha used to swap in the
//   overlay's dark ink. A grey is a weak ink: on the amber active match it falls well under
//   4.5. The renderer still rescues it (enforceContrast()), but a scheme must now give each
//   line type an ink that clears every overlay it can sit under.
// - Both give the error line the plain text's ink, so under any overlay an error line is
//   told from a plain one by its background alone. Red on pink is the answer.
// - Cool and warm keep the shipped selection blue, which over their amber active match makes
//   an olive the ink does not clear: each scheme needs its own selection colour.
//
// Tritanopia is not asserted for these two: they are drafts, not built-ins. Every built-in is
// held to it, below.
//=============================================================================

namespace
{

[[nodiscard]] bool has(const StateSet& states, ElementId element)
{
  return states.test(static_cast<size_t>(element));
}

/// Every contrast failure is on an incomplete line or, where @p selectedActiveToo, on the
/// selected active match; and there are some.
void expectContrastFailsOnlyWhereKnown(const SchemeReport& report, bool selectedActiveToo)
{
  EXPECT_FALSE(report.contrast.empty()) << describeReport(report);
  for (const ContrastFinding& finding : report.contrast)
  {
    const bool selectedActive{has(finding.states, ElementId::SearchMatchActive)
                              && has(finding.states, ElementId::Selection)};
    EXPECT_TRUE(has(finding.states, ElementId::Incomplete) || (selectedActiveToo && selectedActive))
      << describe(finding.states);
  }
}

/// The ink failures are exactly the error line against a plain one, under each of the eight
/// overlay sets an error line can carry: the two inks are the same colour.
void expectErrorInkIsTheTextInk(const SchemeReport& report)
{
  for (const Vision vision : {Vision::Normal, Vision::Protanopia, Vision::Deuteranopia})
  {
    const std::vector<PairFinding> inks{report.inksFor(vision)};
    EXPECT_EQ(inks.size(), 8U) << describeReport(report);
    for (const PairFinding& finding : inks)
    {
      EXPECT_FALSE(has(finding.pair.first, ElementId::Error) || has(finding.pair.first, ElementId::Incomplete))
        << describe(finding.pair.first);
      EXPECT_TRUE(has(finding.pair.second, ElementId::Error)) << describe(finding.pair.second);
      EXPECT_NEAR(finding.distance, 0.0F, 0.01F);
    }
  }
}

}  // namespace

TEST(StyleCheckTests, EveryBuiltInSchemePassesTheCheckUnderEveryVision)
{
  // Every built-in, tritanopia included: whoever starts with
  // the default, or erases their colours, starts able to see every state. An edit to a
  // built-in that breaks any of it fails here, with the report.
  // FView's retune replaced a default that hid a bookmark on an incomplete line (two pale
  // yellows, dE 2.3) and drew its title band in the current line's grey (dE 2.5).
  for (const BuiltInScheme scheme : BUILT_IN_SCHEMES)
  {
    SCOPED_TRACE(nameOf(scheme));
    const SchemeReport report{checkScheme(builtInAppearance(scheme).display.body)};
    EXPECT_TRUE(report.contrast.empty()) << describeReport(report);
    EXPECT_TRUE(report.pairs.empty()) << describeReport(report);
    EXPECT_TRUE(report.inks.empty()) << describeReport(report);
    EXPECT_TRUE(report.regions.empty()) << describeReport(report);
  }
}

TEST(StyleCheckTests, TheDefaultIsTheFViewScheme)
{
  EXPECT_EQ(createDefaultAppearance(), builtInAppearance(BuiltInScheme::FView));
  EXPECT_EQ(BUILT_IN_SCHEMES.front(), BuiltInScheme::FView);
}

TEST(StyleCheckTests, TheCoolSchemesPairsFailOnlyWhereABookmarkReplacesAnErrorLine)
{
  const SchemeReport report{checkScheme(cool())};
  EXPECT_TRUE(report.pairsFor(Vision::Normal).empty()) << describeReport(report);
  EXPECT_TRUE(report.pairsFor(Vision::Protanopia).empty()) << describeReport(report);
  // At full strength a bookmark replaces the error line's pink, and mint and pink converge
  // for a deuteranope. A bookmark at less than full background strength is the fix.
  const std::vector<std::string> expected{"error vs error+bookmark",
                                          "error+currentLine vs error+bookmark+currentLine"};
  EXPECT_EQ(describePairs(report.pairsFor(Vision::Deuteranopia)), expected) << describeReport(report);
  // The lavender title band (#E6E1F0) sits dE 8.6 from the blue current line under it.
  ASSERT_EQ(report.regions.size(), 1U) << describeReport(report);
  EXPECT_EQ(report.regions.front().against, "currentLine");
  // Its selected active match is 4.499: a hair under the floor.
  expectContrastFailsOnlyWhereKnown(report, true);
  expectErrorInkIsTheTextInk(report);
}

TEST(StyleCheckTests, TheWarmSchemesPairsFailOnlyOnABookmarkedCurrentErrorLine)
{
  const SchemeReport report{checkScheme(warm())};
  EXPECT_TRUE(report.regions.empty()) << describeReport(report);
  EXPECT_TRUE(report.pairsFor(Vision::Normal).empty()) << describeReport(report);
  EXPECT_TRUE(report.pairsFor(Vision::Protanopia).empty()) << describeReport(report);
  const std::vector<std::string> expected{"error+currentLine vs error+bookmark+currentLine"};
  EXPECT_EQ(describePairs(report.pairsFor(Vision::Deuteranopia)), expected) << describeReport(report);
  // Its selected active match is 3.6.
  expectContrastFailsOnlyWhereKnown(report, true);
  expectErrorInkIsTheTextInk(report);
}

//=============================================================================
// A tool, not a test: the check's whole report for a settings file, for whoever tunes a
// scheme by hand. It skips itself unless FVIEW_SCHEME_FILE is set, so the suite never depends
// on a file outside the tree (and gtest has no disabled test to announce on every run):
//
//   set FVIEW_SCHEME_FILE=D:\path\settings.json
//   fviewTests --gtest_filter=*ReportForASettingsFile
//
// It replaces the Python prototype, which measured the single-alpha model.
//=============================================================================

TEST(StyleCheckTests, ReportForASettingsFile)
{
  std::string path{};
#ifdef _WIN32
  // MSVC deprecates getenv() (C4996) for _dupenv_s(), which owns its buffer.
  char* value{nullptr};
  size_t size{0};
  if (_dupenv_s(&value, &size, "FVIEW_SCHEME_FILE") == 0 && value != nullptr)
  {
    path = value;
  }
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): _dupenv_s allocates with malloc
  free(value);
#else
  if (const char* value{std::getenv("FVIEW_SCHEME_FILE")}; value != nullptr)
  {
    path = value;
  }
#endif
  if (path.empty())
  {
    GTEST_SKIP() << "FVIEW_SCHEME_FILE is not set";
  }
  std::ifstream file{path};
  ASSERT_TRUE(file.good()) << path;
  const nlohmann::json document{nlohmann::json::parse(file)};
  const auto appearance{document.at("appearance").get<Appearance>()};
  const SchemeReport report{checkScheme(appearance.display.body)};
  std::cout << "contrast " << report.contrast.size() << ", pairs " << report.pairs.size()
            << " (normal " << report.pairsFor(Vision::Normal).size() << ", protan "
            << report.pairsFor(Vision::Protanopia).size() << ", deutan "
            << report.pairsFor(Vision::Deuteranopia).size() << ", tritan "
            << report.pairsFor(Vision::Tritanopia).size() << "), inks " << report.inks.size()
            << ", regions " << report.regions.size() << std::endl
            << describeReport(report);
}
