// FontResolve.h
#pragma once

#include <windows.h>

#include <string>

/// @brief The font family that will ACTUALLY be used for a configured family.
/// @param configured `style::FontSpec::family`, which is empty when the user has not
///        chosen one -- empty means "resolve from `defaultFontFamilyChain()`".
/// @returns @p configured unchanged when it names anything at all; otherwise the first
///          family in the chain that this system actually has.
/// @details **A configured family is never second-guessed.** It came from the platform's
///          own font dialog, and checking it here asks the wrong system: `ChooseFontW`
///          hands back a GDI FACE name ("Copperplate Gothic Light") while
///          `IDWriteFontCollection::FindFamilyName` wants a DirectWrite FAMILY name
///          ("Copperplate Gothic"). Validating one against the other reports a good
///          choice as missing, so the Print tab's summary would say "Consolas" while its
///          preview -- GDI, which accepts the face name -- printed what the user picked.
///          Only the chain is checked, because those
///          names are ours to guess at rather than the user's to choose.
///
///          **One implementation, because a dialog that shows a font name must show the
///          name the renderer will use.** A dialog that displayed the raw stored string would
///          show nothing on a fresh install, where the family is empty: a size with no face
///          beside it, and a font dialog opening with nothing selected.
///
///          Resolution deliberately does not write back: an empty family stays empty in
///          the settings file, which is what keeps it portable between machines that have
///          different fonts. Only the user picking a font in the dialog names one.
[[nodiscard]] std::string resolveFontFamily(const std::string& configured);

/// @brief The family the DirectWrite renderer asks for: @p configured when this system has
///        it, otherwise the chain's.
/// @details resolveFontFamily() keeps a configured family the machine lacks, which is right
///          for a dialog: it shows what the user chose, and the choice survives until the
///          font is installed again. A renderer cannot do the same, because DirectWrite asked
///          for an absent family draws with Segoe UI -- proportional, so a hex dump's columns
///          stop lining up -- and, unlike GDI and Qt, takes no pitch
///          hint to guide its substitute. The contract is in common/PlatformFont.h.
[[nodiscard]] std::string drawnFontFamily(const std::string& configured);

/// @brief The DirectWrite FAMILY name for a GDI LOGFONT.
/// @param logFont a LOGFONTW as `ChooseFontW` filled it in.
/// @returns The family name DirectWrite indexes the face under, or the LOGFONT's own face
///          name when the mapping is unavailable.
/// @details The two vocabularies differ for style-linked families: ChooseFontW offers
///          "Copperplate Gothic Light" and "Copperplate Gothic Bold" as separate faces,
///          while DirectWrite has one family, "Copperplate Gothic", with weights inside
///          it. Storing the face name means the D2D renderer asks for a family that does
///          not exist and DirectWrite substitutes -- which is why choosing Copperplate
///          Gothic on the Display tab produced a default font while Edwardian Script ITC,
///          whose face and family names agree, worked.
///
///          Normalising HERE, at the one boundary where a font is chosen, is what keeps
///          one vocabulary in the settings file. GDI is unharmed by it: a family name in
///          `lfFaceName` matches too, and the weight and slant travel in their own fields.
[[nodiscard]] std::string familyFromLogFont(const LOGFONTW& logFont);
