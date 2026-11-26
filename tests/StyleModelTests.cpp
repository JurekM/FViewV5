#include <algorithm>
#include <optional>

#include <gtest/gtest.h>
#include "StyleModel.h"
#include <nlohmann/json.hpp>

using namespace fview::style;
using json = nlohmann::json;

TEST(StyleModelTests, EverySurfaceTextElementCarriesItsOwnColours)
{
  // Array-backed storage changed the question from "is the element present" to
  // "is it correct": every slot exists by construction, so presence proves
  // nothing and a non-empty check proves only that no factory wrote "". Each
  // surface's Text element is pinned by value instead — furniture's #444444 in
  // particular had no test anywhere.
  const Appearance appearance{createDefaultAppearance()};

  const ElementStyle& displayText{styleFor(appearance.display.body, ElementId::Text)};
  EXPECT_EQ(displayText.foreground, "#24292F");
  EXPECT_EQ(displayText.background, "#FFFFFF");

  const ElementStyle& pageText{styleFor(appearance.page.body, ElementId::Text)};
  EXPECT_EQ(pageText.foreground, "#000000");
  EXPECT_EQ(pageText.background, "#FFFFFF");

  const ElementStyle& furnitureText{styleFor(appearance.page.furniture, ElementId::Text)};
  EXPECT_EQ(furnitureText.foreground, "#444444");
  EXPECT_EQ(furnitureText.background, "#FFFFFF");
}

TEST(StyleModelTests, PageBodyCarriesTheV1PrintForegrounds)
{
  // These four foregrounds are what distinguish the page body from the display
  // surface — print tints the glyphs and leaves the paper white, rather than
  // painting a background band. Asserted exactly as stored: the literals are
  // lowercase in defaultPageBodySurface() and comparison is case-sensitive, so
  // normalising here would let a case change slip through unnoticed.
  const Appearance appearance{createDefaultAppearance()};
  const Surface& page{appearance.page.body};
  EXPECT_EQ(styleFor(page, ElementId::Error).foreground, "#cc0000");
  EXPECT_EQ(styleFor(page, ElementId::Incomplete).foreground, "#886600");
  EXPECT_EQ(styleFor(page, ElementId::Title).foreground, "#0000cc");
  EXPECT_EQ(styleFor(page, ElementId::Bookmark).foreground, "#cc7700");
}

TEST(StyleModelTests, PageBodyAndFurnitureAreDistinctSurfaces)
{
  // Furniture is header/footer text: its own font, and no line states to layer.
  const Appearance appearance{createDefaultAppearance()};
  EXPECT_NE(appearance.page.body.font, appearance.page.furniture.font);
}

TEST(StyleModelTests, DefaultDisplayTextIsDarkInkOnWhite)
{
  const Appearance appearance{createDefaultAppearance()};
  const ElementStyle& text{styleFor(appearance.display.body, ElementId::Text)};
  EXPECT_EQ(text.foreground, "#24292F");
  EXPECT_EQ(text.background, "#FFFFFF");
  EXPECT_FALSE(text.bold);
  EXPECT_FALSE(text.italic);
}

TEST(StyleModelTests, DefaultErrorIsRedOnPink)
{
  // The red ink identifies an error line under any overlay.
  const Appearance appearance{createDefaultAppearance()};
  const ElementStyle& error{styleFor(appearance.display.body, ElementId::Error)};
  EXPECT_EQ(error.foreground, "#7F1216");
  EXPECT_EQ(error.background, "#FFD9D2");
  EXPECT_TRUE(error.bold);
  EXPECT_FALSE(error.italic);
}

TEST(StyleModelTests, DefaultStrengthsReplaceTheBackgroundAndLeaveTheInk)
{
  // std::array<float, N>{} zero-fills, and a background strength of 0 means "contributes
  // nothing": a defaulted LayerSpec must fill 1 explicitly, or every overlay silently
  // disappears. The text strength defaults to 0 on purpose: no overlay touches the ink.
  const LayerSpec layers;
  for (size_t index{0}; index < ELEMENT_COUNT; ++index)
  {
    EXPECT_FLOAT_EQ(layers.backgroundAlpha[index], 1.0F) << "slot " << index;
    EXPECT_FLOAT_EQ(layers.textAlpha[index], 0.0F) << "slot " << index;
  }
}

TEST(StyleModelTests, TheOverlaysAreTheFourStatesLaidOverALine)
{
  for (const ElementId overlay : OVERLAY_ORDER)
  {
    EXPECT_TRUE(isOverlay(overlay)) << nameOf(overlay);
  }
  for (const ElementId other : {ElementId::Text, ElementId::Error, ElementId::Incomplete, ElementId::Title})
  {
    EXPECT_FALSE(isOverlay(other)) << nameOf(other);
  }
}

TEST(StyleModelTests, TheShippedOverlaysLeaveTheInkAloneAndTheLineStatesTint)
{
  // The shipped default touches no ink. The line overlays and the selection tint, so what lies
  // under them still shows; the matches may be opaque, since a match is a span read against
  // the line beside it, not a tint over it.
  const LayerSpec& layers{createDefaultAppearance().display.body.layers};
  for (const ElementId overlay : OVERLAY_ORDER)
  {
    EXPECT_FLOAT_EQ(textAlphaFor(layers, overlay), 0.0F) << nameOf(overlay);
  }
  for (const ElementId tint : {ElementId::Bookmark, ElementId::CurrentLine, ElementId::Selection})
  {
    EXPECT_LT(backgroundAlphaFor(layers, tint), 1.0F) << nameOf(tint);
  }
}

TEST(StyleModelTests, AppearanceSurvivesAJsonRoundTrip)
{
  const Appearance original{createDefaultAppearance()};
  const json encoded = original;
  const auto restored{encoded.get<Appearance>()};
  EXPECT_EQ(original, restored);
}

// Every element is editable since the Qt Display tab grew its element grid, so
// every element's four fields have to survive a save/load. The defaults round
// trip above cannot prove that: almost every shipped bold/italic is false,
// which is exactly what a *dropped* key decodes to, so a serializer that
// forgot the field would still pass it. Here each element gets values that
// differ from both the default and the key-missing outcome.
TEST(StyleModelTests, EveryElementsFieldsSurviveAJsonRoundTrip)
{
  Appearance original{createDefaultAppearance()};
  for (size_t index{0}; index < ELEMENT_COUNT; ++index)
  {
    ElementStyle& style{styleFor(original.display.body, static_cast<ElementId>(index))};
    style.foreground = "#0A0B0C";
    style.background = "#010203";
    style.bold = true;
    style.italic = true;
  }

  const json encoded = original;
  const auto restored{encoded.get<Appearance>()};

  for (size_t index{0}; index < ELEMENT_COUNT; ++index)
  {
    const auto element{static_cast<ElementId>(index)};
    const ElementStyle& style{styleFor(restored.display.body, element)};
    EXPECT_EQ(style.foreground, "#0A0B0C") << nameOf(element);
    EXPECT_EQ(style.background, "#010203") << nameOf(element);
    EXPECT_TRUE(style.bold) << nameOf(element);
    EXPECT_TRUE(style.italic) << nameOf(element);
  }
}

TEST(StyleModelTests, DefaultFontFamiliesAreEmptySoThePlatformChainResolves)
{
  // An empty family means "resolve from defaultFontFamilyChain()". Hardcoding a
  // family here is the bug this replaces: "Consolas" shipped as the default on
  // every platform while defaultFontFamilyChain() had no caller at all, so a
  // fresh Linux install asked for a font that is usually not installed.
  const Appearance appearance{createDefaultAppearance()};
  EXPECT_TRUE(appearance.display.body.font.family.empty());
  EXPECT_TRUE(appearance.page.body.font.family.empty());
  EXPECT_TRUE(appearance.page.furniture.font.family.empty());
}

TEST(StyleModelTests, AnAbsentFamilyKeyLeavesTheTargetFamilyAlone)
{
  // from_json overlays: a document that omits "family" must not reintroduce a
  // hardcoded default over whatever the target already holds.
  FontSpec font;
  font.family = "Iosevka";
  const json document = json::parse(R"({"size": 12.0})");
  document.get_to(font);
  EXPECT_EQ(font.family, "Iosevka");
  EXPECT_FLOAT_EQ(font.size, 12.0F);
}

TEST(StyleModelTests, EveryElementNameRoundTrips)
{
  for (size_t index{0}; index < ELEMENT_COUNT; ++index)
  {
    const auto element{static_cast<ElementId>(index)};
    const auto restored{elementFromName(nameOf(element))};
    ASSERT_TRUE(restored.has_value()) << "no round trip for " << nameOf(element);
    EXPECT_EQ(*restored, element);
  }
}

TEST(StyleModelTests, ElementWireNamesAreExact)
{
  // These strings are the persisted format. Changing one silently orphans that
  // element in every existing settings file, so they are pinned individually
  // rather than checked only for round-tripping.
  EXPECT_STREQ(nameOf(ElementId::Text), "text");
  EXPECT_STREQ(nameOf(ElementId::Error), "error");
  EXPECT_STREQ(nameOf(ElementId::Incomplete), "incomplete");
  EXPECT_STREQ(nameOf(ElementId::Title), "title");
  EXPECT_STREQ(nameOf(ElementId::Bookmark), "bookmark");
  EXPECT_STREQ(nameOf(ElementId::SearchMatch), "searchMatch");
  EXPECT_STREQ(nameOf(ElementId::SearchMatchActive), "searchMatchActive");
  EXPECT_STREQ(nameOf(ElementId::CurrentLine), "currentLine");
}

TEST(StyleModelTests, UnrecognisedElementNameYieldsNullopt)
{
  EXPECT_FALSE(elementFromName("gutter").has_value());   // deliberately not an element
  EXPECT_FALSE(elementFromName("").has_value());
  EXPECT_FALSE(elementFromName("Text").has_value());     // case-sensitive
}

TEST(StyleModelTests, SelectionIsTheLastOverlay)
{
  // Selection is not the OS's (COLOR_HIGHLIGHT / QPalette::Highlight), painted after the
  // text and hiding every state under it. It is an element, composed as a span
  // on top of everything else, and it blends rather than covers.
  EXPECT_EQ(ELEMENT_COUNT, 9U);
  EXPECT_EQ(elementFromName("selection"), ElementId::Selection);
  EXPECT_EQ(OVERLAY_ORDER.back(), ElementId::Selection);
  EXPECT_LT(backgroundAlphaFor(createDefaultAppearance().display.body.layers, ElementId::Selection), 1.0F);
}

TEST(StyleModelTests, PartialDocumentKeepsDefaultsForAbsentKeys)
{
  const json document = json::parse(
    R"({"display":{"body":{"elements":{"text":{"foreground":"#112233"}}}}})");
  const auto appearance{document.get<Appearance>()};
  const Appearance defaults{createDefaultAppearance()};

  // The one specified leaf wins.
  EXPECT_EQ(styleFor(appearance.display.body, ElementId::Text).foreground, "#112233");
  // Its siblings inside the same element keep their defaults.
  EXPECT_EQ(styleFor(appearance.display.body, ElementId::Text).background,
            styleFor(defaults.display.body, ElementId::Text).background);
  // Unmentioned elements keep theirs.
  EXPECT_EQ(styleFor(appearance.display.body, ElementId::Error),
            styleFor(defaults.display.body, ElementId::Error));
  // Unmentioned surfaces keep theirs entirely.
  EXPECT_EQ(appearance.page.body, defaults.page.body);
  EXPECT_EQ(appearance.page.furniture, defaults.page.furniture);
}

TEST(StyleModelTests, AnEmptyDocumentResolvesToTheShippedDefaults)
{
  const auto appearance{json::object().get<Appearance>()};
  EXPECT_EQ(appearance, createDefaultAppearance());
}

TEST(StyleModelTests, UnrecognisedElementNamesAreIgnored)
{
  // "gutter" was an element in v1 and is now derived rather than configured.
  // A file still carrying it must not corrupt the surface or throw.
  const json document = json::parse(
    R"({"display":{"body":{"elements":{"gutter":{"foreground":"#FF0000"}}}}})");
  const auto appearance{document.get<Appearance>()};
  EXPECT_EQ(appearance, createDefaultAppearance());
}

TEST(StyleModelTests, OnlyOverlaysAreWrittenWithStrengths)
{
  // A hand editor sees the four values that do something, not nine of which five do nothing.
  json written;
  to_json(written, createDefaultAppearance().display.body.layers);
  ASSERT_TRUE(written.contains("textAlpha"));
  ASSERT_TRUE(written.contains("backgroundAlpha"));
  EXPECT_EQ(written["backgroundAlpha"].size(), OVERLAY_ORDER.size());
  EXPECT_FALSE(written["backgroundAlpha"].contains("error"));
  EXPECT_FALSE(written.contains("order"));
}

TEST(StyleModelTests, StrengthsAreWrittenReadably)
{
  // 0.3F is 0.30000001192092896 as a double; a file people are invited to edit says 0.3.
  json written;
  to_json(written, createDefaultAppearance().display.body.layers);
  EXPECT_EQ(written["backgroundAlpha"]["currentLine"].dump(), "0.25");
  EXPECT_EQ(written["backgroundAlpha"]["bookmark"].dump(), "0.4");
  EXPECT_EQ(written["backgroundAlpha"]["selection"].dump(), "0.3");
}

TEST(StyleModelTests, APartialStrengthBlockKeepsTheOtherStrengths)
{
  const json document = json::parse(
    R"({"display":{"body":{"layers":{"backgroundAlpha":{"bookmark":0.25}}}}})");
  const auto appearance{document.get<Appearance>()};
  const Appearance defaults{createDefaultAppearance()};
  EXPECT_FLOAT_EQ(backgroundAlphaFor(appearance.display.body.layers, ElementId::Bookmark), 0.25F);
  EXPECT_FLOAT_EQ(backgroundAlphaFor(appearance.display.body.layers, ElementId::CurrentLine),
                  backgroundAlphaFor(defaults.display.body.layers, ElementId::CurrentLine));
  EXPECT_FLOAT_EQ(textAlphaFor(appearance.display.body.layers, ElementId::Bookmark), 0.0F);
}

TEST(StyleModelTests, StrengthsForNonOverlaysAreIgnored)
{
  // Error is a line type, drawn opaque: a strength for it means nothing and is not read.
  const json document = json::parse(
    R"({"display":{"body":{"layers":{"backgroundAlpha":{"error":0.25,"gutter":0.5,"bookmark":"high"}}}}})");
  const auto appearance{document.get<Appearance>()};
  EXPECT_EQ(appearance, createDefaultAppearance());
}

TEST(StyleModelTests, ALayerBlockFromBeforeTheSplitIsIgnored)
{
  // An older shape had "order" and a single "alpha". Neither is read, so such a document takes the default strengths.
  const json document = json::parse(
    R"({"display":{"body":{"layers":{"order":["bookmark"],"alpha":{"bookmark":0.25}}}}})");
  const auto appearance{document.get<Appearance>()};
  EXPECT_EQ(appearance, createDefaultAppearance());
}

TEST(StyleModelTests, APartialFontBlockKeepsTheOtherFontFields)
{
  // Guards the j.value() trap: value() deserializes into a fresh default-constructed
  // FontSpec, so setting only "size" would quietly reset weight and italic.
  //
  // Guarded at the SURFACE level, on a target seeded here, and both of those matter.
  //
  // This test used to overlay a partial document onto a whole Appearance and lean on
  // page.furniture shipping italic=true — a value a fresh FontSpec{} does not share, so an
  // overlay that substituted one would fail the italic assertion. Then the shipped italic
  // was dropped, furniture became numerically identical to FontSpec{} in every
  // field checked, and the test went on passing by exactly the coincidence its own comment
  // warned about. A guard that leans on a shipped default is one edit from guarding
  // nothing.
  //
  // It cannot be re-armed at the Appearance level either: from_json(Appearance&) assigns
  // createDefaultAppearance() before overlaying, deliberately, because each surface has
  // different defaults that a free from_json(Surface&) could not recover on its own. So a
  // seeded Appearance is discarded by design. The trap being guarded lives one level down,
  // in from_json(Surface&), where there is no reseed — which is where this now tests it.
  Surface surface{createDefaultAppearance().page.furniture};
  surface.font.size   = 9.0F;
  surface.font.weight = 600;
  surface.font.italic = true;

  json::parse(R"({"font":{"size":14.0}})").get_to(surface);

  EXPECT_FLOAT_EQ(surface.font.size, 14.0F);
  EXPECT_EQ(surface.font.weight, 600);
  EXPECT_TRUE(surface.font.italic);

  // And the same thing seen through a whole settings document: a partial font block leaves
  // the shipped values for the fields it does not name.
  const json document = json::parse(
    R"({"page":{"furniture":{"font":{"size":14.0}}}})");
  const auto appearance{document.get<Appearance>()};
  const Appearance defaults{createDefaultAppearance()};
  EXPECT_FLOAT_EQ(appearance.page.furniture.font.size, 14.0F);
  EXPECT_EQ(appearance.page.furniture.font.weight, defaults.page.furniture.font.weight);
  EXPECT_EQ(appearance.page.furniture.font.italic, defaults.page.furniture.font.italic);
}
