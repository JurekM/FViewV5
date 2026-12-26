#pragma once

#include <string>
#include <atomic>
#include <vector>
#include <windows.h>

#include "Bookmarks.h"
#include "Formatter.h"
#include "Settings.h"

/// @brief Parameters for a background print job.
struct PrintConfiguration
{
    /// How the sheet is arranged: margins, page size, the header and footer bands.
    fview::SheetLayout page{};
    /// How it is inked: `appearance.page`, both surfaces. Two members, two questions.
    fview::style::Appearance::Page appearance{};
    std::vector<fview::Title> titles{};
    std::string inputPath{};
    std::string inputType{"auto"};
    std::string formatterName{"text"};
    fview::FormatterOptions formatterOptions{};
    uint64_t startOffset{0}; // 0 = top of file
    size_t pagesToPrint{0};  // 0 = print to EOF
    int progressIntervalMs{500};
    fview::Bookmarks bookmarks{};
};
