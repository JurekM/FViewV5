#pragma once

#include <string>
#include <vector>

namespace fview::style
{

/// @brief Fallback fixed-pitch font families for this platform, most preferred first.
/// @details A FontSpec whose `family` is empty means "resolve from this chain":
///          the consumer picks the first family actually installed. Every default
///          surface ships an empty family, so a fresh install is usable without
///          the user opening a settings dialog. One chain serves every surface —
///          there is no separate proportional chain.
///
///          **A configured family this machine lacks** (a new machine, a removed font, a
///          settings file that travelled) is kept, never rewritten: the Settings dialogs
///          go on showing it, and it is used again once the font is back. What is drawn
///          meanwhile is monospace on every path, because left alone three of the four
///          substitute a proportional face: Qt's display and print
///          set `QFont::Monospace` as a style hint, GDI print sets `FIXED_PITCH |
///          FF_MODERN`, and DirectWrite, which takes no hint, is given this chain's
///          answer instead (`drawnFontFamily()`, guiwin32/FontResolve.h). None of these
///          overrides an installed proportional face the user chose.
/// @note    This has no caller in common/. Resolving the chain requires
///          enumerating installed fonts, which is a platform capability: each
///          renderer calls this at font-creation time.
[[nodiscard]] std::vector<std::string> defaultFontFamilyChain();

}  // namespace fview::style
