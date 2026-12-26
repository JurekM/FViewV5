// ColorSchemes.h
// Colours live in a file of their own, apart from settings.json: the current colours in
// colors.json beside it, and any number of named schemes as <name>.colors in the same folder.
// A user who never changes a colour never has a colours file.

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "StyleModel.h"

namespace fview
{

struct Settings;

/// @file
/// @brief What a colours file holds: ink, not type.
/// @details Each element's colours and bold/italic, and the overlay strengths, for all three
///          surfaces -- display, page body, page furniture -- saved and loaded together. Fonts
///          and line spacing stay in settings.json: font names are not portable between
///          machines, and loading a colour scheme must not change the typeface.
///
///          There is no version. The reader is tolerant where that is safe and strict where
///          it is not:
///          - a key this build does not know is ignored (an older build reading a newer file);
///          - a key that is missing takes the FView scheme's value (a newer build reading an
///            older file);
///          - a wrong type, a colour that does not parse, a strength outside 0..1, or a file
///            that is not JSON rejects the WHOLE file.
///          The price of no version is one rule: a key never changes meaning. When a meaning
///          changes, the key gets a new name.

/// @brief The colours of @p appearance as a colours file holds them.
[[nodiscard]] nlohmann::json colorsToJson(const style::Appearance& appearance);

/// @brief Read a colours document over the FView scheme.
/// @param problem Set to what is wrong, naming the key, when the document is rejected.
/// @returns The FView appearance with the document's colours laid over it, or nullopt.
[[nodiscard]] std::optional<style::Appearance> colorsFromJson(const nlohmann::json& jsn,
                                                              std::string& problem);

/// @brief Copy every surface's colours from @p from into @p to, leaving its type alone.
void adoptColors(const style::Appearance& from, style::Appearance& into);

/// @brief Whether two appearances have the same colours, whatever their type.
[[nodiscard]] bool sameColors(const style::Appearance& one, const style::Appearance& two);

/// What reading a colours file came to.
struct ColorsRead
{
  enum class Outcome
  {
    Loaded,
    Missing,   ///< no file: the FView scheme, and nothing is written until colours change
    Rejected,  ///< see `problem`
  };
  Outcome outcome{Outcome::Missing};
  /// The file's colours when Loaded; the FView scheme otherwise.
  style::Appearance colors{style::createDefaultAppearance()};
  std::string problem{};
};

/// @brief Read a colours file. Logs the outcome: loaded at info, rejected at warn.
[[nodiscard]] ColorsRead readColors(const std::filesystem::path& path);

/// @brief Write @p appearance's colours to @p path, creating the folder. Logs the outcome.
[[nodiscard]] bool writeColors(const style::Appearance& appearance,
                               const std::filesystem::path& path);

/// @brief Startup: lay the current colours file over @p settings' appearance.
/// @details A missing or rejected file leaves the FView scheme. settings.json holds no colours
///          (Settings::fromJson() resets them), so this is the only place they come from.
/// @returns The status-line note for a rejected file, empty otherwise.
[[nodiscard]] std::string loadColorsInto(Settings& settings, const std::filesystem::path& path);

/// One entry in the scheme picker: a built-in, or a .colors file.
/// @details An entry is known by its kind, never by its label, so no file name can pass for a
///          built-in: a file named "Winter.colors" is listed among the files and read from disk.
struct SchemeChoice
{
  std::optional<style::BuiltInScheme> builtIn{};
  std::filesystem::path file{};  ///< empty for a built-in
  std::string name{};            ///< the built-in's name, or the file name without .colors
};

/// The extension of a named scheme file.
inline constexpr const char* SCHEME_EXTENSION{".colors"};

/// @brief The picker's entries: the built-ins first, in their fixed order, then every
///        .colors file in @p folder, sorted by name. The folder is read once, when called.
[[nodiscard]] std::vector<SchemeChoice> availableSchemes(const std::filesystem::path& folder);

/// @brief The folder schemes are listed from: the one the current colours file is in.
[[nodiscard]] std::filesystem::path schemeFolder(const std::filesystem::path& colorsFile);

/// "FView (built-in, default)", "Winter (built-in)", or the file's name.
[[nodiscard]] std::string schemeLabel(const SchemeChoice& choice);

/// @brief The colours of one picker entry. A built-in always loads; a file may be rejected.
///        Logs the outcome.
[[nodiscard]] ColorsRead readScheme(const SchemeChoice& choice);

/// The status line for a scheme that would not load: "Color scheme 'x' not loaded: <why>".
[[nodiscard]] std::string schemeNotLoadedText(const SchemeChoice& choice, const ColorsRead& read);

}  // namespace fview
