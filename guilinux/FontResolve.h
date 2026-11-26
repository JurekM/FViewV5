// FontResolve.h
#pragma once

#include <string>

/// @brief The font family that will ACTUALLY be used for a configured family.
/// @param configured `style::FontSpec::family`, empty when the user has not chosen one --
///        empty means "resolve from `defaultFontFamilyChain()`".
/// @returns @p configured unchanged when it names anything at all; otherwise the first
///          family in the chain this system has installed, or the system's own fixed font
///          when none of them is present.
/// @details The Win32 counterpart is `guiwin32/FontResolve.h`, and it exists for the same
///          reason: a dialog that shows a font name must show the name the renderer will
///          use, so both resolve the chain the same way.
///
///          **A configured family is honoured, full stop -- not checked for pitch and not
///          checked for existence.** It came from QFontDialog. The probe this replaced
///          asked `QFontInfo::fixedPitch()`, which conflates "is it installed" with "is it
///          monospace", so an explicitly chosen proportional face was silently swapped for
///          a monospace one; and an existence check would repeat the Win32 mistake of
///          answering with a different font than the one stored. Only the chain is
///          checked, because those names are ours rather than the user's.
[[nodiscard]] std::string resolveFontFamily(const std::string& configured);
