// PageAttributes.cpp
#include "PageAttributes.h"

#include <commdlg.h>   // DEVNAMES
#include <winspool.h>

#include <algorithm>
#include <charconv>
#include <cwchar>

#include <spdlog/spdlog.h>
#include <wil/resource.h>

#include "Helpers.h"

// windows.h defines min/max as macros, which swallow the std:: templates below.
// PrintTab.cpp and VirtualScrollView.cpp do the same for the same reason.
#if defined(min)
#undef min
#endif
#if defined(max)
#undef max
#endif

namespace
{
/// @brief Characters per entry in a DC_PAPERNAMES array — fixed by the API, not by us.
constexpr size_t PAPER_NAME_CHARS{64};

/// @brief The default printer's name, or an empty string when there is none.
[[nodiscard]] std::wstring defaultPrinterName()
{
  DWORD chars{0};
  GetDefaultPrinterW(nullptr, &chars);  // Fails by design; reports the size it needs
  if (chars == 0)
  {
    return {};
  }

  std::wstring name(chars, L'\0');
  if (GetDefaultPrinterW(name.data(), &chars) == 0)
  {
    return {};
  }

  // chars counts the terminator, which the string supplies for itself.
  name.resize(0 < chars ? chars - 1 : 0);
  return name;
}

/// @brief This printer's paper names, in the same order as its DC_PAPERS ids.
[[nodiscard]] std::vector<std::wstring> paperNames(const std::wstring& printer)
{
  const int count{DeviceCapabilitiesW(printer.c_str(), nullptr, DC_PAPERNAMES,
                                       nullptr, nullptr)};
  if (count <= 0)
  {
    return {};
  }

  std::vector<wchar_t> buffer(static_cast<size_t>(count) * PAPER_NAME_CHARS, L'\0');
  if (DeviceCapabilitiesW(printer.c_str(), nullptr, DC_PAPERNAMES,
                           buffer.data(), nullptr) != count)
  {
    return {};
  }

  std::vector<std::wstring> names;
  names.reserve(static_cast<size_t>(count));
  for (size_t entry{0}; entry < static_cast<size_t>(count); ++entry)
  {
    // Entries are fixed-width and are NOT terminated when a name fills the field.
    const wchar_t* text{buffer.data() + entry * PAPER_NAME_CHARS};
    names.emplace_back(text, wcsnlen(text, PAPER_NAME_CHARS));
  }
  return names;
}

/// @brief A DeviceCapabilities list that comes back as an array of WORDs (DC_PAPERS, DC_BINS).
[[nodiscard]] std::vector<WORD> wordCapability(const std::wstring& printer, WORD capability)
{
  const int count{DeviceCapabilitiesW(printer.c_str(), nullptr, capability,
                                       nullptr, nullptr)};
  if (count <= 0)
  {
    return {};
  }

  std::vector<WORD> values(static_cast<size_t>(count), 0);
  if (DeviceCapabilitiesW(printer.c_str(), nullptr, capability,
                           reinterpret_cast<LPWSTR>(values.data()), nullptr) != count)
  {
    return {};
  }
  return values;
}

/// @brief Write the stored page attributes into a driver-supplied DEVMODE.
/// @details Each is validated against this printer first, and a value it cannot honour is
///          left out so the driver's own default stands. That is the whole graceful-
///          degradation contract: settings files travel between machines, page sizes and
///          trays do not.
void applyStoredAttributes(const std::wstring& printerName,
                            const fview::SheetLayout& page,
                            const fview::PrinterSettings& printer,
                            DEVMODEW& devMode)
{
  if (!page.size.empty())
  {
    if (const auto paperId{matchPaperId(paperNames(printerName),
                                        wordCapability(printerName, DC_PAPERS),
                                        fview::m2w(page.size))})
    {
      devMode.dmPaperSize = static_cast<short>(*paperId);
      devMode.dmFields |= DM_PAPERSIZE;
      // DM_FORMNAME is deliberately not set alongside it: when a DEVMODE declares both,
      // which one wins is the driver's choice, and dmPaperSize is the half that was just
      // checked against this printer's own list.
    }
    else
    {
      SPDLOG_WARN("Page size '{}' is not offered by '{}'; keeping the driver default",
                  page.size, fview::w2m(printerName));
    }
  }

  if (const auto orientation{parseOrientation(page.orientation)})
  {
    devMode.dmOrientation = *orientation;
    devMode.dmFields |= DM_ORIENTATION;
  }
  else if (!page.orientation.empty())
  {
    SPDLOG_WARN("Orientation '{}' is neither 'portrait' nor 'landscape'; keeping the "
                 "driver default", page.orientation);
  }

  if (!printer.source.empty())
  {
    if (const auto bin{matchPaperSource(wordCapability(printerName, DC_BINS),
                                        printer.source)})
    {
      devMode.dmDefaultSource = static_cast<short>(*bin);
      devMode.dmFields |= DM_DEFAULTSOURCE;
    }
    else
    {
      SPDLOG_WARN("Paper source '{}' is not a tray '{}' has; keeping the driver default",
                  printer.source, fview::w2m(printerName));
    }
  }
}
}  // namespace

// ─── The Windows side ─────────────────────────────────────────────────────────

HGLOBAL createSeededDevMode(const fview::SheetLayout& page,
                             const fview::PrinterSettings& printer)
{
  std::wstring printerName{defaultPrinterName()};
  if (printerName.empty())
  {
    SPDLOG_INFO("No default printer; page attributes stay at the driver default");
    return nullptr;
  }

  HANDLE hPrinter{nullptr};
  if (OpenPrinterW(printerName.data(), &hPrinter, nullptr) == 0)
  {
    SPDLOG_WARN("OpenPrinter('{}') failed: {}", fview::w2m(printerName), GetLastError());
    return nullptr;
  }
  const auto closePrinter{wil::scope_exit([&] { ClosePrinter(hPrinter); })};

  const LONG size{DocumentPropertiesW(nullptr, hPrinter, printerName.data(),
                                       nullptr, nullptr, 0)};
  if (size < static_cast<LONG>(sizeof(DEVMODEW)))
  {
    SPDLOG_WARN("DocumentProperties sized '{}' at {} bytes; keeping the driver default",
                fview::w2m(printerName), size);
    return nullptr;
  }

  // The size covers dmDriverExtra as well as the documented struct, which is exactly why
  // it is asked for rather than assumed: the driver's private tail is most of what makes
  // keeping a DEVMODE worth doing at all.
  std::vector<BYTE> seed(static_cast<size_t>(size), 0);
  auto* input{reinterpret_cast<DEVMODEW*>(seed.data())};
  if (DocumentPropertiesW(nullptr, hPrinter, printerName.data(),
                           input, nullptr, DM_OUT_BUFFER) != IDOK)
  {
    return nullptr;
  }

  applyStoredAttributes(printerName, page, printer, *input);

  HGLOBAL handle{GlobalAlloc(GHND, static_cast<SIZE_T>(size))};
  if (handle == nullptr)
  {
    return nullptr;
  }

  auto* merged{static_cast<DEVMODEW*>(GlobalLock(handle))};
  if (merged == nullptr)
  {
    GlobalFree(handle);
    return nullptr;
  }

  // Back through the driver rather than handing our edited copy straight to a dialog: this
  // is what reconciles the fields we set with everything else in the DEVMODE, and it is
  // the driver's own chance to refuse a combination it cannot print.
  const LONG applied{DocumentPropertiesW(nullptr, hPrinter, printerName.data(),
                                          merged, input, DM_IN_BUFFER | DM_OUT_BUFFER)};
  GlobalUnlock(handle);

  if (applied != IDOK)
  {
    SPDLOG_WARN("DocumentProperties refused the seeded page attributes for '{}'",
                fview::w2m(printerName));
    GlobalFree(handle);
    return nullptr;
  }

  return handle;
}

HGLOBAL createSeededDevNames()
{
  std::wstring printer{defaultPrinterName()};
  if (printer.empty())
  {
    return nullptr;
  }

  HANDLE hPrinter{nullptr};
  if (OpenPrinterW(printer.data(), &hPrinter, nullptr) == 0)
  {
    return nullptr;
  }
  const auto closePrinter{wil::scope_exit([&] { ClosePrinter(hPrinter); })};

  // Level 2 carries the driver and port names, which the queue name alone does not give.
  DWORD needed{0};
  GetPrinterW(hPrinter, 2, nullptr, 0, &needed);
  if (needed == 0)
  {
    return nullptr;
  }

  std::vector<BYTE> info(needed, 0);
  if (GetPrinterW(hPrinter, 2, info.data(), needed, &needed) == 0)
  {
    return nullptr;
  }

  const auto* details{reinterpret_cast<const PRINTER_INFO_2W*>(info.data())};
  const std::wstring driver{details->pDriverName != nullptr ? details->pDriverName : L""};
  const std::wstring device{details->pPrinterName != nullptr ? details->pPrinterName
                                                             : printer.c_str()};
  const std::wstring port{details->pPortName != nullptr ? details->pPortName : L""};

  // DEVNAMES is a header of three offsets followed by the three strings it points at.
  // The offsets are in CHARACTERS from the start of the structure, not bytes.
  constexpr size_t HEADER_CHARS{sizeof(DEVNAMES) / sizeof(wchar_t)};
  const size_t total{HEADER_CHARS + driver.size() + device.size() + port.size() + 3};

  HGLOBAL handle{GlobalAlloc(GHND, total * sizeof(wchar_t))};
  if (handle == nullptr)
  {
    return nullptr;
  }

  auto* names{static_cast<DEVNAMES*>(GlobalLock(handle))};
  if (names == nullptr)
  {
    GlobalFree(handle);
    return nullptr;
  }

  auto* text{reinterpret_cast<wchar_t*>(names)};
  size_t offset{HEADER_CHARS};
  const auto append{[&](const std::wstring& value)
  {
    const auto position{static_cast<WORD>(offset)};
    std::copy_n(value.c_str(), value.size() + 1, text + offset);
    offset += value.size() + 1;
    return position;
  }};

  names->wDriverOffset = append(driver);
  names->wDeviceOffset = append(device);
  names->wOutputOffset = append(port);
  // Not DN_DEFAULTPRN, even though this IS the default printer. The flag invites the
  // dialog to re-resolve the printer for itself, and re-resolving is the behaviour whose
  // absence we are relying on: the pair is to be taken as given, so that the DEVMODE
  // beside it is taken as given too.
  names->wDefault = 0;

  GlobalUnlock(handle);
  return handle;
}

HGLOBAL cloneDevMode(HGLOBAL source)
{
  if (source == nullptr)
  {
    return nullptr;
  }

  auto* from{static_cast<const BYTE*>(GlobalLock(source))};
  if (from == nullptr)
  {
    return nullptr;
  }
  const auto unlockSource{wil::scope_exit([&] { GlobalUnlock(source); })};

  const SIZE_T size{GlobalSize(source)};
  if (size == 0)
  {
    return nullptr;
  }

  HGLOBAL copy{GlobalAlloc(GHND, size)};
  if (copy == nullptr)
  {
    return nullptr;
  }

  auto* target{static_cast<BYTE*>(GlobalLock(copy))};
  if (target == nullptr)
  {
    GlobalFree(copy);
    return nullptr;
  }

  std::copy_n(from, size, target);
  GlobalUnlock(copy);
  return copy;
}

void readPageAttributes(HGLOBAL hDevMode, fview::SheetLayout& page,
                         fview::PrinterSettings& printer)
{
  if (hDevMode == nullptr)
  {
    return;
  }

  auto* devMode{static_cast<const DEVMODEW*>(GlobalLock(hDevMode))};
  if (devMode == nullptr)
  {
    return;
  }
  const auto unlock{wil::scope_exit([&] { GlobalUnlock(hDevMode); })};

  if ((devMode->dmFields & DM_ORIENTATION) != 0)
  {
    page.orientation = orientationName(devMode->dmOrientation);
  }

  // dmFormName is the name this driver uses, which is the value we store. Drivers vary in
  // whether they set it, so a DEVMODE that reports a size but no name for it has the name
  // looked up in the printer's own list — storing the raw id instead would put a number in
  // the settings file that nothing else, on either platform, can read back.
  std::wstring form{};
  if ((devMode->dmFields & DM_FORMNAME) != 0)
  {
    form.assign(devMode->dmFormName, wcsnlen(devMode->dmFormName, CCHFORMNAME));
  }
  if (form.empty() && (devMode->dmFields & DM_PAPERSIZE) != 0)
  {
    const std::wstring printerName{defaultPrinterName()};
    form = paperNameFor(paperNames(printerName), wordCapability(printerName, DC_PAPERS),
                        static_cast<WORD>(devMode->dmPaperSize));
  }
  if (!form.empty())
  {
    page.size = fview::w2m(form);
  }

  if ((devMode->dmFields & DM_DEFAULTSOURCE) != 0)
  {
    printer.source = std::to_string(devMode->dmDefaultSource);
  }
}

// ─── The parts that decide ────────────────────────────────────────────────────

std::optional<WORD> matchPaperId(const std::vector<std::wstring>& names,
                                  const std::vector<WORD>& ids,
                                  const std::wstring& formName)
{
  if (formName.empty())
  {
    return std::nullopt;
  }

  // The two lists are parallel arrays from one API and should be the same length; the
  // shorter of them governs rather than being trusted, because indexing past a driver's
  // short reply would be a crash rather than a wrong paper.
  const size_t count{std::min(names.size(), ids.size())};
  for (size_t entry{0}; entry < count; ++entry)
  {
    if (names[entry] == formName)
    {
      return ids[entry];
    }
  }
  return std::nullopt;
}

std::wstring paperNameFor(const std::vector<std::wstring>& names,
                           const std::vector<WORD>& ids,
                           WORD paperId)
{
  const size_t count{std::min(names.size(), ids.size())};
  for (size_t entry{0}; entry < count; ++entry)
  {
    if (ids[entry] == paperId)
    {
      return names[entry];
    }
  }
  return {};
}

std::optional<short> parseOrientation(const std::string& value)
{
  if (value == "portrait")
  {
    return static_cast<short>(DMORIENT_PORTRAIT);
  }
  if (value == "landscape")
  {
    return static_cast<short>(DMORIENT_LANDSCAPE);
  }
  return std::nullopt;
}

std::string orientationName(short dmOrientation)
{
  return dmOrientation == DMORIENT_LANDSCAPE ? "landscape" : "portrait";
}

std::optional<WORD> matchPaperSource(const std::vector<WORD>& bins,
                                      const std::string& value)
{
  int parsed{0};
  const char* const last{value.data() + value.size()};
  const auto [stopped, error]{std::from_chars(value.data(), last, parsed)};
  if (error != std::errc{} || stopped != last)
  {
    return std::nullopt;
  }
  if (parsed < 0 || 0xFFFF < parsed)
  {
    return std::nullopt;
  }

  const auto bin{static_cast<WORD>(parsed)};
  if (bins.empty())
  {
    // An empty list means the driver named no trays, not that this one is absent.
    return bin;
  }
  if (std::find(bins.begin(), bins.end(), bin) == bins.end())
  {
    return std::nullopt;
  }
  return bin;
}
