#pragma once

#include <array>
#include <cassert>
#include <bitset>
#include <compare>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "Utilities.h"   // fview::RgbColor

namespace fview::style
{

/// @brief The closed set of styleable elements. Text is the base every
///        composition starts from; the rest are states layered over it.
enum class ElementId
{
  Text,
  Error,
  Incomplete,
  Title,
  Bookmark,
  SearchMatch,
  SearchMatchActive,
  CurrentLine,
  /// The user's selection: ours, composed as a span like a match, on top of everything.
  /// Not the OS's (COLOR_HIGHLIGHT / QPalette::Highlight): a system colour painted after the
  /// text hides every state under it, clashes with a scheme and cannot blend. The cost, accepted:
  /// Windows High Contrast users no longer get their system selection colour.
  Selection,
  Count   // sentinel: not an element. Keeps ELEMENT_COUNT in step with the enum.
          // Never a valid argument to nameOf, never a value elementFromName returns,
          // never a valid argument to styleFor or the strength accessors, and never in
          // OVERLAY_ORDER.
};

inline constexpr size_t ELEMENT_COUNT{static_cast<size_t>(ElementId::Count)};

/// @brief The element's persisted name. Total — every enumerator has one.
[[nodiscard]] const char* nameOf(ElementId element);

/// @brief Parse a persisted element name. Unrecognised names yield nullopt so
///        callers can ignore them rather than inventing an element.
[[nodiscard]] std::optional<ElementId> elementFromName(std::string_view name);

/// @brief Active line states, indexed by ElementId.
/// @note The Text bit is never set: Text is the base every composition starts
///       from, not a state that can be layered over it.
using StateSet = std::bitset<ELEMENT_COUNT>;

/// @brief Build a StateSet from a list of states. Setting Text is meaningless
///        rather than harmful — compose() never reads Text from the set.
[[nodiscard]] inline StateSet stateSet(std::initializer_list<ElementId> states)
{
  StateSet set;
  for (const ElementId state : states)
  {
    set.set(static_cast<size_t>(state));
  }
  return set;
}

/// @brief Font for a surface's body. Never per element — the Windows dialog has
///        always said "Family and size shared by all elements".
struct FontSpec
{
  std::string family{};       // empty = resolve from defaultFontFamilyChain()
  float       size{10.0F};    // typographic points
  int         weight{400};    // 100-1000, the surface's base weight
  bool        italic{false};

  auto operator<=>(const FontSpec&) const = default;
};

/// @brief One element's style. Every field concrete — no optionals.
struct ElementStyle
{
  std::string foreground{"#000000"};
  std::string background{"#FFFFFF"};
  bool        bold{false};
  bool        italic{false};

  auto operator<=>(const ElementStyle&) const = default;
};

using ElementTable = std::array<ElementStyle, ELEMENT_COUNT>;

/// @brief The overlays, back to front: the states drawn OVER a line, each blending its colours
///        in by two strengths. Every other element is drawn opaque: Text is the base, Error
///        and Incomplete are the line types that replace it, and Title is a region.
/// @details The order is fixed, not data. The line overlays (bookmark, current line) come before the spans
///          (match, active match, selection), because after F3 the active match always IS the
///          current line and must not be tinted by it. Selection is last: it is what the user
///          is doing now, and it blends, so what lies under it still shows. A wrong order is a
///          defect no user could diagnose from a dialog, which is why there is no dialog for
///          it and no settings key.
inline constexpr std::array<ElementId, 5> OVERLAY_ORDER{
  ElementId::Bookmark, ElementId::CurrentLine, ElementId::SearchMatch, ElementId::SearchMatchActive,
  ElementId::Selection};

[[nodiscard]] constexpr bool isOverlay(ElementId element)
{
  for (const ElementId overlay : OVERLAY_ORDER)
  {
    if (overlay == element)
    {
      return true;
    }
  }
  return false;
}

/// @brief A per-element array with every slot set to @p value. A value-initialised std::array
///        would zero-fill, and for a background strength 0 means "contributes nothing": every
///        overlay would vanish silently.
[[nodiscard]] constexpr std::array<float, ELEMENT_COUNT> filledAlpha(float value)
{
  std::array<float, ELEMENT_COUNT> alpha{};
  alpha.fill(value);
  return alpha;
}

/// @brief How strongly each overlay blends in: one strength for its text colour, one for its
///        background, each from 0 (leaves the colour below alone) to 1 (replaces it).
/// @details Two strengths, not one, because an overlay that tints a row must not also drag the
///          text toward its own foreground. With a single alpha, a current line meant to darken
///          the row 15% darkened the ink 15% too, which only looked harmless on black text.
///          The text strength defaults to 0, so the ink of every line type survives any stack
///          of overlays: an error line stays red on its pink whatever is laid over it. Only overlays read these; the other slots are unused.
///
///          Strengths have no control in either Settings dialog, by decision: they live in the
///          settings file for whoever tunes a scheme by hand, and the dialogs must pass them
///          through untouched.
struct LayerSpec
{
  std::array<float, ELEMENT_COUNT> textAlpha{filledAlpha(0.0F)};
  std::array<float, ELEMENT_COUNT> backgroundAlpha{filledAlpha(1.0F)};

  auto operator<=>(const LayerSpec&) const = default;
};

struct Surface
{
  FontSpec     font{};
  ElementTable elements{};
  LayerSpec    layers{};
  /// Multiplier on the font's line height.
  /// @details Here rather than in a shared "common settings" section because it is not one
  ///          value shared by two media -- it is the same concept per medium, which is what
  ///          this model's display/page split already expresses. Screen wants air (1.2),
  ///          paper wants density (1.0), and they should differ. It sits beside `font`
  ///          because it is a property of the text block in the same way font size is; the
  ///          renderers were already taking the two together as a pair before it moved here.
  ///          `page.furniture` carries one nothing reads -- headers and footers are single
  ///          lines -- which is the same harmless kind of unused as `searchMatch` on paper.
  float        lineSpacing{1.2F};

  auto operator<=>(const Surface&) const = default;
};

/// @brief Index of `element`, clamped into range.
/// @details ElementId::Count is a legal enum value and any int can be cast to an
///          ElementId, so an out-of-range subscript is reachable by a caller mistake
///          rather than by anything in this header. The assert catches that where it can
///          be fixed; the clamp contains it where it cannot, collapsing every bad value
///          to Text -- the base element every composition starts from -- rather than to
///          an arbitrary state. Compiles to a CMOV, no branch (checked on godbolt),
///          and `.size()` rather than ELEMENT_COUNT ties the bound to the
///          container it guards.
[[nodiscard]] inline size_t elementIndex(ElementId element, size_t size)
{
  assert(element != ElementId::Count);
  const size_t index{static_cast<size_t>(element)};
  return index < size ? index : 0;
}

[[nodiscard]] inline ElementStyle& styleFor(Surface& surface, ElementId element)
{
  return surface.elements[elementIndex(element, surface.elements.size())];
}

[[nodiscard]] inline const ElementStyle& styleFor(const Surface& surface, ElementId element)
{
  return surface.elements[elementIndex(element, surface.elements.size())];
}

[[nodiscard]] inline float& textAlphaFor(LayerSpec& layers, ElementId element)
{
  return layers.textAlpha[elementIndex(element, layers.textAlpha.size())];
}

[[nodiscard]] inline float textAlphaFor(const LayerSpec& layers, ElementId element)
{
  return layers.textAlpha[elementIndex(element, layers.textAlpha.size())];
}

[[nodiscard]] inline float& backgroundAlphaFor(LayerSpec& layers, ElementId element)
{
  return layers.backgroundAlpha[elementIndex(element, layers.backgroundAlpha.size())];
}

[[nodiscard]] inline float backgroundAlphaFor(const LayerSpec& layers, ElementId element)
{
  return layers.backgroundAlpha[elementIndex(element, layers.backgroundAlpha.size())];
}

struct Appearance
{
  struct Display
  {
    Surface body{};

    auto operator<=>(const Display&) const = default;
  } display;

  struct Page
  {
    Surface body{};
    Surface furniture{};   // header and footer

    auto operator<=>(const Page&) const = default;
  } page;

  auto operator<=>(const Appearance&) const = default;
};

/// @brief The output of composition — resolved, ready to paint.
/// @note Colours are RgbColor, not hex strings: renderers convert straight to
///       D2D1_COLOR_F or QColor, so a string here would mean re-parsing hex on
///       every line of every frame.
/// @note Deliberately not serialized; it is the runtime output of composition,
///       never persisted.
struct ResolvedStyle
{
  RgbColor foreground{.red = 0, .green = 0, .blue = 0};
  RgbColor background{.red = 255, .green = 255, .blue = 255};
  bool     bold{false};
  bool     italic{false};
};

/// @brief Shipped defaults: the FView colour scheme, and the shipped fonts and spacing.
[[nodiscard]] Appearance createDefaultAppearance();

/// @brief The colour schemes built into the program, in the order the picker lists them.
/// @details FView is the default -- what createDefaultAppearance() returns. Every built-in
///          passes checkScheme() under all four kinds of vision:
///          someone with a vision impairment starts off able to see every state, and may then
///          change anything. StyleCheckTests holds each one there.
enum class BuiltInScheme
{
  FView,
  Winter,
};

inline constexpr std::array<BuiltInScheme, 2> BUILT_IN_SCHEMES{BuiltInScheme::FView,
                                                               BuiltInScheme::Winter};

/// "FView", "Winter": the scheme's name as the picker shows it.
[[nodiscard]] const char* nameOf(BuiltInScheme scheme);

/// @brief The whole appearance a built-in scheme defines. Only its colours are ever used --
///        fonts and line spacing are not part of a scheme (ColorSchemes.h) -- but returning a
///        complete Appearance keeps it one type with the rest.
[[nodiscard]] Appearance builtInAppearance(BuiltInScheme scheme);

/// @note Deserialization overlays rather than replaces: from_json(Appearance&)
///       seeds createDefaultAppearance() and then applies whatever the document
///       specifies, and from_json for FontSpec, ElementStyle and Surface keep
///       the target's existing value for any absent key. This is deliberately
///       unlike nlohmann's usual whole-value semantics — with array-backed
///       elements, replace semantics would turn a partial document into nine
///       value-initialised elements, which reads as configuration rather than
///       as absence. Unrecognised element names are ignored, not rejected.
void to_json(nlohmann::json& jsn, const FontSpec& font);
void from_json(const nlohmann::json& jsn, FontSpec& font);
void to_json(nlohmann::json& jsn, const ElementStyle& element);
void from_json(const nlohmann::json& jsn, ElementStyle& element);
void to_json(nlohmann::json& jsn, const LayerSpec& layers);
void from_json(const nlohmann::json& jsn, LayerSpec& layers);
void to_json(nlohmann::json& jsn, const Surface& surface);
void from_json(const nlohmann::json& jsn, Surface& surface);
void to_json(nlohmann::json& jsn, const Appearance& appearance);
void from_json(const nlohmann::json& jsn, Appearance& appearance);

}  // namespace fview::style
