#include <gtest/gtest.h>

#include "../guiwin32/PageAttributes.h"

#include <commdlg.h>   // DEVNAMES
#include <winspool.h>

#include <cwchar>

#include <wil/resource.h>

#include "../guiwin32/Helpers.h"
#include "Settings.h"

//=============================================================================
// The page attributes a settings file carries -- page size, orientation, tray --
// have to survive a move to a machine whose printer does not have them. These
// cover the deciding half of that: what is applied, what is refused, and what a
// refusal falls back to. The Windows half around them (OpenPrinter,
// DocumentProperties, the dialogs) needs a printer and is verified by using it.
//=============================================================================

namespace
{
/// The shape DeviceCapabilities hands back: two parallel arrays, names and ids.
const std::vector<std::wstring> PAPER_NAMES{L"Letter", L"A4", L"Legal"};
const std::vector<WORD> PAPER_IDS{DMPAPER_LETTER, DMPAPER_A4, DMPAPER_LEGAL};
}

//=============================================================================
// Paper size
//=============================================================================

TEST(PageAttributesTests, MatchPaperId_FindsAName)
{
  const auto id{matchPaperId(PAPER_NAMES, PAPER_IDS, L"A4")};
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(*id, DMPAPER_A4);
}

TEST(PageAttributesTests, MatchPaperId_UnknownNameIsRefused)
{
  // The graceful-degradation case: a settings file written where "B5 (JIS)" exists,
  // opened where it does not. The driver's own default has to stand.
  EXPECT_FALSE(matchPaperId(PAPER_NAMES, PAPER_IDS, L"B5 (JIS)").has_value());
}

TEST(PageAttributesTests, MatchPaperId_MatchIsExact)
{
  // Not case-folded and not trimmed, matching Linux's QPageSize::key() comparison.
  // A near-miss degrades to the driver default rather than guessing at a paper.
  EXPECT_FALSE(matchPaperId(PAPER_NAMES, PAPER_IDS, L"letter").has_value());
  EXPECT_FALSE(matchPaperId(PAPER_NAMES, PAPER_IDS, L"Letter ").has_value());
}

TEST(PageAttributesTests, MatchPaperId_EmptyNameIsRefused)
{
  EXPECT_FALSE(matchPaperId(PAPER_NAMES, PAPER_IDS, L"").has_value());
}

TEST(PageAttributesTests, MatchPaperId_NoPrinterListIsRefused)
{
  EXPECT_FALSE(matchPaperId({}, {}, L"Letter").has_value());
}

TEST(PageAttributesTests, MatchPaperId_ShortIdListDoesNotOverrun)
{
  // A driver that answers DC_PAPERNAMES and DC_PAPERS with different counts is
  // malformed, but it must not be a crash: only the common prefix is searched, so
  // the name past the end of the id list simply is not found.
  const std::vector<WORD> shortIds{DMPAPER_LETTER};
  EXPECT_EQ(matchPaperId(PAPER_NAMES, shortIds, L"Letter").value_or(0), DMPAPER_LETTER);
  EXPECT_FALSE(matchPaperId(PAPER_NAMES, shortIds, L"Legal").has_value());
}

TEST(PageAttributesTests, PaperNameFor_FindsAnId)
{
  EXPECT_EQ(paperNameFor(PAPER_NAMES, PAPER_IDS, DMPAPER_LEGAL), L"Legal");
}

TEST(PageAttributesTests, PaperNameFor_UnknownIdIsEmpty)
{
  // The fallback path in readPageAttributes: a DEVMODE naming a size this printer
  // does not list leaves pageSizeKey alone rather than storing a bare number.
  EXPECT_TRUE(paperNameFor(PAPER_NAMES, PAPER_IDS, DMPAPER_ENV_C5).empty());
}

//=============================================================================
// Orientation -- the one field whose stored vocabulary both platforms share
//=============================================================================

TEST(PageAttributesTests, ParseOrientation_TheTwoStoredWords)
{
  EXPECT_EQ(parseOrientation("portrait").value_or(0), DMORIENT_PORTRAIT);
  EXPECT_EQ(parseOrientation("landscape").value_or(0), DMORIENT_LANDSCAPE);
}

TEST(PageAttributesTests, ParseOrientation_AnythingElseIsRefused)
{
  // Including the capitalised spellings: what guilinux/MainWindow.cpp writes is lower
  // case, and this is the one field a settings file carries intact between the two
  // platforms. Accepting "Landscape" here would let a Windows-only spelling into the
  // file that Linux would then silently ignore.
  EXPECT_FALSE(parseOrientation("Landscape").has_value());
  EXPECT_FALSE(parseOrientation("").has_value());
  EXPECT_FALSE(parseOrientation("sideways").has_value());
}

TEST(PageAttributesTests, OrientationName_WritesWhatLinuxWrites)
{
  EXPECT_EQ(orientationName(DMORIENT_LANDSCAPE), "landscape");
  EXPECT_EQ(orientationName(DMORIENT_PORTRAIT), "portrait");
}

TEST(PageAttributesTests, OrientationName_UndefinedValueReadsAsPortrait)
{
  // DEVMODE defines 1 and 2 only. Anything else is not landscape, which is the same
  // ternary Qt's side stores through -- keeping the two files' vocabulary identical is
  // worth more than distinguishing a value no driver produces.
  EXPECT_EQ(orientationName(0), "portrait");
  EXPECT_EQ(orientationName(99), "portrait");
}

TEST(PageAttributesTests, Orientation_RoundTrips)
{
  EXPECT_EQ(parseOrientation(orientationName(DMORIENT_PORTRAIT)).value_or(0),
            DMORIENT_PORTRAIT);
  EXPECT_EQ(parseOrientation(orientationName(DMORIENT_LANDSCAPE)).value_or(0),
            DMORIENT_LANDSCAPE);
}

//=============================================================================
// Paper source
//=============================================================================

TEST(PageAttributesTests, MatchPaperSource_FindsABinThePrinterHas)
{
  const std::vector<WORD> bins{DMBIN_UPPER, DMBIN_LOWER, DMBIN_MANUAL};
  const auto bin{matchPaperSource(bins, std::to_string(DMBIN_LOWER))};
  ASSERT_TRUE(bin.has_value());
  EXPECT_EQ(*bin, DMBIN_LOWER);
}

TEST(PageAttributesTests, MatchPaperSource_AbsentBinIsRefused)
{
  // A tray from the machine the file came from. Printing to a tray that is not there
  // is worse than printing to the default one.
  const std::vector<WORD> bins{DMBIN_UPPER};
  EXPECT_FALSE(matchPaperSource(bins, std::to_string(DMBIN_MANUAL)).has_value());
}

TEST(PageAttributesTests, MatchPaperSource_NoBinListAcceptsTheValue)
{
  // An empty list means the driver named no trays, not that this one is absent. This is
  // the position Linux is in permanently -- QPrinter::supportedPaperSources() is
  // Windows-only -- and it leaves the value for the spooler to resolve.
  EXPECT_EQ(matchPaperSource({}, "7").value_or(0), 7);
}

TEST(PageAttributesTests, MatchPaperSource_NonNumericIsRefused)
{
  const std::vector<WORD> bins{DMBIN_UPPER};
  EXPECT_FALSE(matchPaperSource(bins, "upper").has_value());
  EXPECT_FALSE(matchPaperSource(bins, "").has_value());
  EXPECT_FALSE(matchPaperSource(bins, "1 ").has_value());
  EXPECT_FALSE(matchPaperSource(bins, "1x").has_value());
}

TEST(PageAttributesTests, MatchPaperSource_OutOfRangeIsRefused)
{
  // dmDefaultSource is a short; a number that cannot fit one never named a tray.
  EXPECT_FALSE(matchPaperSource({}, "70000").has_value());
  EXPECT_FALSE(matchPaperSource({}, "-1").has_value());
}

//=============================================================================
// Against whatever printer this machine actually has.
//
// These are gated on capability, not just on presence, because a build machine
// may have no printer at all and a developer's may have a label printer, a fax
// driver or a plotter as its default. A test that asserts what the attached
// device cannot do reports a red build for something that is not a defect, so
// each of these first asks the driver whether the property it checks is even
// meaningful here, and skips when it is not. The only way one of them fails is
// a driver that claims a capability and then disagrees with this code about it.
//
// The queries below call Windows directly rather than reusing PageAttributes'
// own lookups: an oracle that shares its code with the thing it checks is not
// an oracle.
//=============================================================================

namespace
{
/// Characters per DC_PAPERNAMES entry, fixed by the API.
constexpr size_t DEVICE_PAPER_NAME_CHARS{64};

[[nodiscard]] std::wstring defaultPrinter()
{
  DWORD chars{0};
  GetDefaultPrinterW(nullptr, &chars);
  if (chars == 0)
  {
    return {};
  }

  std::wstring name(chars, L'\0');
  if (GetDefaultPrinterW(name.data(), &chars) == 0)
  {
    return {};
  }
  name.resize(0 < chars ? chars - 1 : 0);
  return name;
}

[[nodiscard]] std::vector<std::wstring> devicePaperNames(const std::wstring& printer)
{
  const int count{DeviceCapabilitiesW(printer.c_str(), nullptr, DC_PAPERNAMES,
                                       nullptr, nullptr)};
  if (count <= 0)
  {
    return {};
  }

  std::vector<wchar_t> buffer(static_cast<size_t>(count) * DEVICE_PAPER_NAME_CHARS, L'\0');
  if (DeviceCapabilitiesW(printer.c_str(), nullptr, DC_PAPERNAMES,
                           buffer.data(), nullptr) != count)
  {
    return {};
  }

  std::vector<std::wstring> names;
  for (size_t entry{0}; entry < static_cast<size_t>(count); ++entry)
  {
    const wchar_t* text{buffer.data() + entry * DEVICE_PAPER_NAME_CHARS};
    names.emplace_back(text, wcsnlen(text, DEVICE_PAPER_NAME_CHARS));
  }
  return names;
}

/// DC_ORIENTATION is the rotation landscape needs -- 90 or 270. Zero means the device has
/// no landscape at all, which a label or receipt printer really can report.
[[nodiscard]] bool supportsLandscape(const std::wstring& printer)
{
  const int rotation{DeviceCapabilitiesW(printer.c_str(), nullptr, DC_ORIENTATION,
                                          nullptr, nullptr)};
  return rotation == 90 || rotation == 270;
}
}

TEST(PageAttributesTests, DriverRoundTrip_APaperOtherThanTheDefaultSurvives)
{
  const std::wstring printer{defaultPrinter()};
  if (printer.empty())
  {
    GTEST_SKIP() << "No default printer on this machine";
  }

  fview::SheetLayout driverDefault{};
  fview::PrinterSettings driverTray{};
  const wil::unique_hglobal fromDriver{createSeededDevMode(driverDefault, driverTray)};
  if (!fromDriver)
  {
    GTEST_SKIP() << "The default printer would not open";
  }
  readPageAttributes(fromDriver.get(), driverDefault, driverTray);

  // A paper the printer offers that it is NOT already using. Seeding with the default
  // proves nothing: a name that fails to match degrades to that same default, so the
  // assertion would hold whether the lookup worked or not. Asking for a different paper is
  // what makes the check able to fail -- and what it checks is the assumption no unit test
  // can reach, that the name a DEVMODE reports is spelled the way DC_PAPERNAMES lists it,
  // since seeding looks the stored name up in that list.
  std::string target{};
  for (const std::wstring& name : devicePaperNames(printer))
  {
    const std::string candidate{fview::w2m(name)};
    if (!candidate.empty() && candidate != driverDefault.size)
    {
      target = candidate;
      break;
    }
  }
  if (target.empty())
  {
    GTEST_SKIP() << "This printer offers no second paper size to switch to";
  }

  fview::SheetLayout page{};
  page.size = target;
  const wil::unique_hglobal seeded{createSeededDevMode(page, fview::PrinterSettings{})};
  ASSERT_TRUE(seeded);

  fview::SheetLayout readBack{};
  fview::PrinterSettings readBackTray{};
  readPageAttributes(seeded.get(), readBack, readBackTray);
  EXPECT_EQ(readBack.size, target);
}

TEST(PageAttributesTests, DriverRoundTrip_LandscapeSurvives)
{
  const std::wstring printer{defaultPrinter()};
  if (printer.empty())
  {
    GTEST_SKIP() << "No default printer on this machine";
  }
  if (!supportsLandscape(printer))
  {
    GTEST_SKIP() << "This printer has no landscape orientation";
  }

  fview::SheetLayout page{};
  page.orientation = "landscape";
  const wil::unique_hglobal seeded{createSeededDevMode(page, fview::PrinterSettings{})};
  ASSERT_TRUE(seeded);

  fview::SheetLayout readBack{};
  fview::PrinterSettings readBackTray{};
  readPageAttributes(seeded.get(), readBack, readBackTray);
  // The defect in one line: this is the value that used to reach nothing at all.
  EXPECT_EQ(readBack.orientation, "landscape");
}

TEST(PageAttributesTests, DriverRoundTrip_DevNamesNamesTheDefaultPrinter)
{
  const std::wstring printer{defaultPrinter()};
  if (printer.empty())
  {
    GTEST_SKIP() << "No default printer on this machine";
  }

  const wil::unique_hglobal names{createSeededDevNames()};
  ASSERT_TRUE(names);

  const auto* devNames{static_cast<const DEVNAMES*>(GlobalLock(names.get()))};
  ASSERT_NE(devNames, nullptr);
  // DEVNAMES is a header followed by its strings, at offsets counted in wchar_t from its start.
  const auto* text{reinterpret_cast<const wchar_t*>(devNames)};  // NOLINT(*-reinterpret-cast)
  const size_t chars{GlobalSize(names.get()) / sizeof(wchar_t)};

  // The offsets are in CHARACTERS from the start of the structure. Writing them in bytes
  // is the easy mistake here, and it would land past the end or halfway into a string --
  // where the dialog would read a name that does not match any printer and quietly go back
  // to its own defaults, which is the failure this whole pairing exists to stop.
  EXPECT_LT(static_cast<size_t>(devNames->wDriverOffset), chars);
  EXPECT_LT(static_cast<size_t>(devNames->wDeviceOffset), chars);
  EXPECT_LT(static_cast<size_t>(devNames->wOutputOffset), chars);

  EXPECT_EQ(std::wstring{text + devNames->wDeviceOffset}, printer);
  EXPECT_FALSE(std::wstring{text + devNames->wDriverOffset}.empty());
  EXPECT_EQ(text[chars - 1], L'\0');  // the last string ends inside the block

  GlobalUnlock(names.get());
}
