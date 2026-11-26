#pragma once

#include <QString>
#include <QWidget>

#include <StyleModel.h>

/// @file Font selection, shared by every tab that picks a font.
/// @details Font selection always goes through the
/// platform's system font dialog — QFontDialog here, ChooseFontW on Windows — never a family
/// combo plus a size spinner. Two controls have to be kept in step by hand, cannot offer the
/// styles a face actually has, and preview nothing. One home for it so the Display and Print
/// tabs cannot drift apart in what a chosen font means.
namespace fviewqt
{

/// The two points on the 100-1000 weight scale a Bold checkbox can express. Everything
/// between them is reachable only through the font dialog, which is why a checkbox reads the
/// scale rather than owning it.
constexpr int NORMAL_WEIGHT{400};
constexpr int BOLD_WEIGHT{700};

/// @brief One line describing a FontSpec, e.g. "Nimbus Mono PS, 10pt bold italic".
/// @details Names the RESOLVED family: an empty family means "whatever the chain finds", and
///          a summary reading ", 10pt" tells the user nothing about what they will get.
[[nodiscard]] QString fontSummary(const fview::style::FontSpec& spec);

/// @brief Open QFontDialog seeded from @p spec and write the result back into it.
/// @param monospacedOnly restrict the dialog to fixed-pitch faces — for text whose column
///        alignment a proportional face destroys.
/// @return true if the dialog was accepted and @p spec was written; false if it was
///         cancelled, in which case @p spec is untouched.
/// @details Deliberately touches no summary widget: the caller updates its own, because the
///          Print tab has a second thing to refresh afterwards and the Display tab does not.
bool chooseFont(QWidget* parent, fview::style::FontSpec& spec, bool monospacedOnly);

}  // namespace fviewqt
