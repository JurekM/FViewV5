#include "StyleModel.h"
#include "JsonRead.h"

#include <array>
#include <cmath>

namespace fview::style
{

namespace
{

/// Indexed by ElementId. Order must match the enum exactly — EveryElementNameRoundTrips
/// and ElementWireNamesAreExact together pin that.
constexpr std::array<const char*, ELEMENT_COUNT> ELEMENT_WIRE_NAMES{
  "text", "error", "incomplete", "title", "bookmark",
  "searchMatch", "searchMatchActive", "currentLine", "selection"};

/// The table is sized by ELEMENT_COUNT, so adding an enumerator before Count without
/// adding its name here leaves that slot value-initialised to nullptr. Nothing else
/// diagnoses that: the build succeeds, and the element serialises under nameOf()'s
/// fallback and fails to parse back.
constexpr bool everyElementHasAWireName()
{
  // std::all_of is only constexpr from C++20, so a plain loop keeps this assert free of
  // any library constexpr dependency — it must hold on the Windows build too.
  // NOLINTNEXTLINE(readability-use-anyofallof)
  for (const char* name : ELEMENT_WIRE_NAMES)
  {
    if (name == nullptr)
    {
      return false;
    }
  }
  return true;
}

static_assert(everyElementHasAWireName(),
              "every ElementId needs an entry in ELEMENT_WIRE_NAMES");

}  // namespace

const char* nameOf(ElementId element)
{
  auto index{static_cast<size_t>(element)};
  return ELEMENT_WIRE_NAMES.size() <= index ? "UNKNOWN" :
         ELEMENT_WIRE_NAMES[index] ? ELEMENT_WIRE_NAMES[index] :
         "UNKNOWN";
}

std::optional<ElementId> elementFromName(std::string_view name)
{
  for (size_t index{0}; index < ELEMENT_COUNT; ++index)
  {
    if (ELEMENT_WIRE_NAMES[index] && name == ELEMENT_WIRE_NAMES[index])
    {
      return static_cast<ElementId>(index);
    }
  }
  return std::nullopt;
}

namespace
{

/// The shipped strengths. Text strength 0 on every overlay, so none touches the ink: each line
/// type is recognised by its ink whatever is laid over it (the safe default). The line overlays and the selection tint; the two matches are opaque, since a
/// match is a span read against the line beside it, not a tint over it.
LayerSpec defaultLayers()
{
  LayerSpec layers;
  backgroundAlphaFor(layers, ElementId::Bookmark)          = 0.40F;
  backgroundAlphaFor(layers, ElementId::CurrentLine)       = 0.25F;
  backgroundAlphaFor(layers, ElementId::SearchMatch)       = 1.00F;
  backgroundAlphaFor(layers, ElementId::SearchMatchActive) = 1.00F;
  backgroundAlphaFor(layers, ElementId::Selection)         = 0.30F;
  return layers;
}

/// The FView scheme, the shipped default, tuned until it passes fview::style::checkScheme() under all four kinds of
/// vision (StyleCheckTests holds it there, as it holds every built-in). Its reasons,
/// so a future edit knows what it is trading:
/// - Dark slate ink rather than black, on white.
/// - A blue current line and a green bookmark: two hues that stay apart for every
///   colour-vision deficiency the check simulates, and both tints, so they combine.
/// - Yellow and amber matches, from the Okabe-Ito colour-blind-safe palette (values chosen by
///   hand, not copied). The amber is lighter than Okabe-Ito's own so a coloured ink still
///   clears 4.5:1 on it.
/// - Red ink on pink for errors: the ink identifies the line under any overlay;
///   the bookmark only tints the pink.
/// - Slate-navy italic for incomplete lines: an ink of its own, 10 dE from the body ink, yet
///   dark enough for every overlay.
/// - A parchment title band, chosen away from the current line's blue, since the first body
///   line under the band is often the current one.
/// - The selection is a light blue tint: ours, blended, so a selected match still reads as one.
Surface defaultDisplaySurface()
{
  Surface surface;
  surface.font = FontSpec{.family = {}, .size = 10.0F, .weight = 400, .italic = false};
  styleFor(surface, ElementId::Text)              = ElementStyle{.foreground = "#24292F", .background = "#FFFFFF", .bold = false, .italic = false};
  styleFor(surface, ElementId::Error)             = ElementStyle{.foreground = "#7F1216", .background = "#FFD9D2", .bold = true,  .italic = false};
  styleFor(surface, ElementId::Incomplete)        = ElementStyle{.foreground = "#33406E", .background = "#FFFFFF", .bold = false, .italic = true };
  styleFor(surface, ElementId::Title)             = ElementStyle{.foreground = "#24292F", .background = "#E3DCC8", .bold = true,  .italic = false};
  styleFor(surface, ElementId::Bookmark)          = ElementStyle{.foreground = "#24292F", .background = "#66D966", .bold = false, .italic = false};
  styleFor(surface, ElementId::SearchMatch)       = ElementStyle{.foreground = "#24292F", .background = "#F9EE8F", .bold = false, .italic = false};
  styleFor(surface, ElementId::SearchMatchActive) = ElementStyle{.foreground = "#24292F", .background = "#F2B84B", .bold = false, .italic = false};
  styleFor(surface, ElementId::CurrentLine)       = ElementStyle{.foreground = "#24292F", .background = "#3D8BD9", .bold = false, .italic = false};
  styleFor(surface, ElementId::Selection)         = ElementStyle{.foreground = "#24292F", .background = "#3399FF", .bold = false, .italic = false};
  surface.layers = defaultLayers();
  return surface;
}

/// The Winter scheme: whites, sky blue, silver, charcoal, spruce, holly. Pale but
/// not pastel. It passes checkScheme() at a single point -- every neighbour tried fails a pair
/// or two -- so an edit here will almost always need the check's report to put right. Reasons:
/// - Charcoal ink on snow white.
/// - A sky-blue current line, tilted slightly toward periwinkle: that tilt is what keeps it
///   apart from the spruce bookmark under tritanopia, where blue and green converge.
/// - The selection is the deep winter blue, the strongest tint: a pale ice-blue selection
///   vanished over the current line.
/// - A pale lemon match, the low winter sun, and a dusk-lilac active match. Silver and steel
///   blue were tried for the active match and both fell to the lightness of a bookmarked
///   current line; lilac differs from spruce over sky on both colour axes.
/// - Holly ink for errors, on white: #7E071B is the brightest red that keeps 4.5:1 on an
///   error line that is bookmarked, current and selected at once. A true holly red (#B01E2E)
///   falls to 2.9 there. A frost-grey background cost that corner its contrast too.
/// - Slate-navy italic for incomplete lines; a silver title band.
Surface winterDisplaySurface()
{
  Surface surface{defaultDisplaySurface()};
  styleFor(surface, ElementId::Text)              = ElementStyle{.foreground = "#1F252C", .background = "#FFFFFF", .bold = false, .italic = false};
  styleFor(surface, ElementId::Error)             = ElementStyle{.foreground = "#7E071B", .background = "#FFFFFF", .bold = true,  .italic = false};
  styleFor(surface, ElementId::Incomplete)        = ElementStyle{.foreground = "#22396A", .background = "#FFFFFF", .bold = false, .italic = true };
  styleFor(surface, ElementId::Title)             = ElementStyle{.foreground = "#1F252C", .background = "#BCC4CC", .bold = true,  .italic = false};
  styleFor(surface, ElementId::Bookmark)          = ElementStyle{.foreground = "#1F252C", .background = "#2E7D62", .bold = false, .italic = false};
  styleFor(surface, ElementId::SearchMatch)       = ElementStyle{.foreground = "#1F252C", .background = "#F6F1A0", .bold = false, .italic = false};
  styleFor(surface, ElementId::SearchMatchActive) = ElementStyle{.foreground = "#1F252C", .background = "#DABAF3", .bold = false, .italic = false};
  styleFor(surface, ElementId::CurrentLine)       = ElementStyle{.foreground = "#1F252C", .background = "#5994CF", .bold = false, .italic = false};
  styleFor(surface, ElementId::Selection)         = ElementStyle{.foreground = "#1F252C", .background = "#2A78D6", .bold = false, .italic = false};
  LayerSpec& layers{surface.layers};
  backgroundAlphaFor(layers, ElementId::Bookmark)          = 0.30F;
  backgroundAlphaFor(layers, ElementId::CurrentLine)       = 0.30F;
  backgroundAlphaFor(layers, ElementId::SearchMatch)       = 1.00F;
  backgroundAlphaFor(layers, ElementId::SearchMatchActive) = 1.00F;
  backgroundAlphaFor(layers, ElementId::Selection)         = 0.28F;
  return surface;
}

Surface defaultPageBodySurface()
{
  Surface surface;
  surface.font = FontSpec{.family = {}, .size = 10.0F, .weight = 400, .italic = false};
  // 1.0 is what PrintSettings::lineSpacing shipped with: paper wants density where the
  // screen wants air, which is the whole reason this is per-surface and not shared.
  surface.lineSpacing = 1.0F;
  // Print foregrounds are the v1 PrintSettings colours; backgrounds default to
  // the paper (white) and are not painted until a user sets them.
  styleFor(surface, ElementId::Text)              = ElementStyle{.foreground = "#000000", .background = "#FFFFFF", .bold = false, .italic = false};
  styleFor(surface, ElementId::Error)             = ElementStyle{.foreground = "#cc0000", .background = "#FFFFFF", .bold = true,  .italic = false};
  styleFor(surface, ElementId::Incomplete)        = ElementStyle{.foreground = "#886600", .background = "#FFFFFF", .bold = false, .italic = true };
  styleFor(surface, ElementId::Title)             = ElementStyle{.foreground = "#0000cc", .background = "#FFFFFF", .bold = true,  .italic = false};
  styleFor(surface, ElementId::Bookmark)          = ElementStyle{.foreground = "#cc7700", .background = "#FFFFFF", .bold = false, .italic = false};
  styleFor(surface, ElementId::SearchMatch)       = ElementStyle{.foreground = "#000000", .background = "#FFFFFF", .bold = false, .italic = false};
  styleFor(surface, ElementId::SearchMatchActive) = ElementStyle{.foreground = "#000000", .background = "#FFFFFF", .bold = false, .italic = false};
  styleFor(surface, ElementId::CurrentLine)       = ElementStyle{.foreground = "#000000", .background = "#FFFFFF", .bold = false, .italic = false};
  // Selection does not print; white keeps it inert should anything ever compose this surface.
  styleFor(surface, ElementId::Selection)         = ElementStyle{.foreground = "#000000", .background = "#FFFFFF", .bold = false, .italic = false};
  surface.layers = defaultLayers();
  return surface;
}

Surface defaultPageFurnitureSurface()
{
  Surface surface;
  // The family stays empty, which resolves through defaultFontFamilyChain() -- and that
  // chain is MONOSPACE. PrintSettings::headerFont shipped "Arial", so adopting this
  // surface as the header's source changed the shipped header from proportional to
  // fixed-pitch. Naming a family here would reintroduce exactly the bug the empty-family
  // rule exists to stop (a fresh Linux install asking for a font nobody installed), while
  // the chain at least asks the system what it has. This is deliberate: body and furniture pull
  // their default from one definition, and there is no proportional chain for furniture. Anyone wanting Arial picks it in the Print
  // tab's font dialog.
  //
  // Upright, not italic. The italic also came from PrintSettings::headerFont and no reason
  // for it was ever recorded; slant is a font property like any other and belongs to
  // whoever opens the dialog, not to the shipped default.
  surface.font = FontSpec{.family = {}, .size = 9.0F, .weight = 400, .italic = false};
  surface.lineSpacing = 1.0F;
  styleFor(surface, ElementId::Text) = ElementStyle{.foreground = "#444444", .background = "#FFFFFF", .bold = false, .italic = false};
  surface.layers = LayerSpec{};  // furniture has no line states
  return surface;
}

}  // namespace

/// @brief The shipped defaults.
///
/// An overlay's stored foreground is not what it shows: with the shipped text strength of 0 it
/// leaves the ink alone, so the value is inert until a scheme gives that overlay a strength.
Appearance createDefaultAppearance()
{
  Appearance appearance;
  appearance.display.body   = defaultDisplaySurface();
  appearance.page.body      = defaultPageBodySurface();
  appearance.page.furniture = defaultPageFurnitureSurface();
  return appearance;
}

const char* nameOf(BuiltInScheme scheme)
{
  switch (scheme)
  {
  case BuiltInScheme::Winter: return "Winter";
  case BuiltInScheme::FView:  break;
  }
  return "FView";
}

// The page surfaces are FView's in both until Winter is given inks of its own: nothing checks
// print colours, so a matching set would be judged on paper.
Appearance builtInAppearance(BuiltInScheme scheme)
{
  Appearance appearance{createDefaultAppearance()};
  if (scheme == BuiltInScheme::Winter)
  {
    appearance.display.body = winterDisplaySurface();
  }
  return appearance;
}

void to_json(nlohmann::json& jsn, const FontSpec& font)
{
  jsn = nlohmann::json{{"family", font.family}, {"size", font.size},
                        {"weight", font.weight}, {"italic", font.italic}};
}

void from_json(const nlohmann::json& jsn, FontSpec& font)
{
  // readIfValid, not value(): a wrong-typed leaf is ignored rather than thrown, and a
  // "font" that is not an object at all is ignored whole (see JsonRead.h).
  detail::readIfValid(jsn, "family", font.family);
  detail::readIfValid(jsn, "size", font.size);
  detail::readIfValid(jsn, "weight", font.weight);
  detail::readIfValid(jsn, "italic", font.italic);
}

void to_json(nlohmann::json& jsn, const ElementStyle& element)
{
  jsn = nlohmann::json{{"foreground", element.foreground}, {"background", element.background},
                        {"bold", element.bold}, {"italic", element.italic}};
}

void from_json(const nlohmann::json& jsn, ElementStyle& element)
{
  detail::readIfValid(jsn, "foreground", element.foreground);
  detail::readIfValid(jsn, "background", element.background);
  detail::readIfValid(jsn, "bold", element.bold);
  detail::readIfValid(jsn, "italic", element.italic);
}

namespace
{

/// A strength as the settings file shows it: three decimals, so a hand editor reads 0.15 rather
/// than the float's 0.15000000596046448.
[[nodiscard]] double readableAlpha(float alpha)
{
  constexpr double SCALE{1000.0};
  return std::round(static_cast<double>(alpha) * SCALE) / SCALE;
}

[[nodiscard]] nlohmann::json overlayAlphas(const std::array<float, ELEMENT_COUNT>& alpha)
{
  nlohmann::json values = nlohmann::json::object();
  for (const ElementId overlay : OVERLAY_ORDER)
  {
    values[nameOf(overlay)] = readableAlpha(alpha[static_cast<size_t>(overlay)]);
  }
  return values;
}

/// Overlay one strength table. Only overlays have strengths; a name that is not one is ignored
/// like any unrecognised name, and so is a value that is not a number.
void readOverlayAlphas(const nlohmann::json& jsn, const char* key, std::array<float, ELEMENT_COUNT>& alpha)
{
  const auto table{jsn.find(key)};
  if (table == jsn.end() || !table->is_object())
  {
    return;
  }
  for (const auto& [name, value] : table->items())
  {
    if (const auto element{elementFromName(name)}; element && isOverlay(*element) && value.is_number())
    {
      alpha[static_cast<size_t>(*element)] = value.get<float>();
    }
  }
}

}  // namespace

// Only the overlays are written: nothing else has a strength, and a table that listed every
// element would invite editing values that do nothing. The order is not written either -- it
// is fixed (OVERLAY_ORDER). A document from before the split, with "order" and a single
// "alpha", has neither key read: its strengths take the defaults, with no migration, as
// everything is before publication.
void to_json(nlohmann::json& jsn, const LayerSpec& layers)
{
  jsn = nlohmann::json{{"textAlpha", overlayAlphas(layers.textAlpha)},
                        {"backgroundAlpha", overlayAlphas(layers.backgroundAlpha)}};
}

void from_json(const nlohmann::json& jsn, LayerSpec& layers)
{
  readOverlayAlphas(jsn, "textAlpha", layers.textAlpha);
  readOverlayAlphas(jsn, "backgroundAlpha", layers.backgroundAlpha);
}

void to_json(nlohmann::json& jsn, const Surface& surface)
{
  nlohmann::json elements = nlohmann::json::object();
  for (size_t index{0}; index < ELEMENT_COUNT; ++index)
  {
    elements[nameOf(static_cast<ElementId>(index))] = surface.elements[index];
  }
  jsn = nlohmann::json{{"font", surface.font}, {"elements", elements},
                        {"layers", surface.layers},
                        {"lineSpacing", surface.lineSpacing}};
}

void from_json(const nlohmann::json& jsn, Surface& surface)
{
  // find + get_to, never j.value(): `value()` default-constructs a fresh T and
  // deserializes into that, so a partial "font" block would silently reset the
  // fields it omits instead of leaving the target's values alone. get_to passes
  // the target by reference, which is what makes the overlay actually overlay.
  if (const auto font{jsn.find("font")}; font != jsn.end())
  {
    font->get_to(surface.font);
  }

  if (const auto elements{jsn.find("elements")}; elements != jsn.end() && elements->is_object())
  {
    for (const auto& [name, value] : elements->items())
    {
      if (!value.is_object())
      {
        continue;
      }
      if (const auto element{elementFromName(name)}; element)
      {
        value.get_to(styleFor(surface, *element));
      }
    }
  }

  if (const auto layers{jsn.find("layers")}; layers != jsn.end())
  {
    layers->get_to(surface.layers);
  }

  detail::readIfValid(jsn, "lineSpacing", surface.lineSpacing);
}

void to_json(nlohmann::json& jsn, const Appearance& appearance)
{
  nlohmann::json display = nlohmann::json::object();
  display["body"] = appearance.display.body;

  nlohmann::json page = nlohmann::json::object();
  page["body"]      = appearance.page.body;
  page["furniture"] = appearance.page.furniture;

  jsn = nlohmann::json{{"display", display}, {"page", page}};
}

void from_json(const nlohmann::json& jsn, Appearance& appearance)
{
  // Seed, then overlay. nlohmann default-constructs the target before calling
  // from_json, and each surface has different defaults — display, page body and
  // page furniture disagree — so a free from_json(Surface&) cannot recover them
  // on its own. Seeding here is what lets every surface inherit its own.
  appearance = createDefaultAppearance();

  if (const auto display{jsn.find("display")}; display != jsn.end())
  {
    if (const auto body{display->find("body")}; body != display->end())
    {
      body->get_to(appearance.display.body);
    }
  }

  if (const auto page{jsn.find("page")}; page != jsn.end())
  {
    if (const auto body{page->find("body")}; body != page->end())
    {
      body->get_to(appearance.page.body);
    }
    if (const auto furniture{page->find("furniture")}; furniture != page->end())
    {
      furniture->get_to(appearance.page.furniture);
    }
  }
}

}  // namespace fview::style
