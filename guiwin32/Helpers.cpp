#include "Helpers.h"
#include "messages.h"

#include <map>
#include <sstream>

#if defined(min)
#undef min
#endif
#if defined(max)
#undef max
#endif

namespace fview
{

std::string w2m(const std::wstring_view& wide)
{
  std::string result{};
  if (!wide.empty())
  {
    const int wsize{static_cast<int>(wide.size())};
    const int size{WideCharToMultiByte(CP_UTF8, 0, wide.data(), wsize, nullptr, 0, nullptr, nullptr)};
    result.resize(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), wsize, &result[0], size, nullptr, nullptr);
  }
  return result;
}

std::wstring m2w(const std::string_view& multi)
{
  std::wstring result{};
  if (!multi.empty())
  {
    const int msize{static_cast<int>(multi.size())};
    const int size{MultiByteToWideChar(CP_UTF8, 0, multi.data(), msize, nullptr, 0)};
    result.resize(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, multi.data(), msize, &result[0], size);
  }
  return result;
}

#ifdef _WIN32_WINNT
#undef _WIN32_WINNT
#endif
// Microsoft's macro, raised here so the message-name table below sees the newer messages.
// NOLINTNEXTLINE(*-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp,*-identifier-naming)
#define _WIN32_WINNT 0x06F0

#include <WinUser.h>

#ifndef BCM_FIRST
#define BCM_FIRST               0x1600      // Button control messages
#endif

#ifndef CCM_FIRST
#define CCM_FIRST               0x2000      // Common control shared messages
#endif

#ifndef CBM_FIRST
#define CBM_FIRST               0x1700      // Combobox control messages
#endif

#ifndef ECM_FIRST
#define ECM_FIRST               0x1500      // Edit control messages
#endif

#ifndef HDM_FIRST
#define HDM_FIRST               0x1200      // Header messages
#endif

#ifndef LVM_FIRST
#define LVM_FIRST               0x1000      // ListView messages
#endif

#ifndef NM_FIRST
#define NM_FIRST                0x0000      // Notification messages
#endif

#ifndef PGM_FIRST
#define PGM_FIRST               0x1400      // Pager control messages
#endif

#ifndef TCM_FIRST
#define TCM_FIRST               0x1300      // Tab control messages
#endif

#ifndef TV_FIRST
#define TV_FIRST                0x1100      // TreeView messages
#endif

#ifndef BCN_FIRST
#define BCN_FIRST               (0U-1250U)
#endif

#ifndef CBEN_FIRST
#define CBEN_FIRST              (0U-800U)       // combo box ex
#endif

#ifndef CDM_FIRST
#define CDM_FIRST               (WM_USER + 100)
#endif

#ifndef CDN_FIRST
#define CDN_FIRST               (0U-601U)       // common dialog (new)
#endif

#ifndef DTN_FIRST
#define DTN_FIRST               (0U-740U)       // datetimepick
#endif

#ifndef DTN_FIRST2
#define DTN_FIRST2              (0U-753U)       // datetimepick2
#endif

#ifndef EN_FIRST
#define EN_FIRST                (0U-1520U)      // edit control
#endif

#ifndef HDN_FIRST
#define HDN_FIRST               (0U-300U)       // header
#endif

#ifndef IPN_FIRST
#define IPN_FIRST               (0U-860U)       // internet address
#endif

#ifndef LVN_FIRST
#define LVN_FIRST               (0U-100U)       // listview
#endif

#ifndef MCN_FIRST
#define MCN_FIRST               (0U-746U)       // monthcal
#endif

#ifndef PGN_FIRST
#define PGN_FIRST               (0U-900U)       // Pager Control
#endif

#ifndef RBN_FIRST
#define RBN_FIRST               (0U-831U)       // rebar
#endif

#ifndef SBN_FIRST
#define SBN_FIRST               (0U-880U)       // status bar
#endif

#ifndef TBN_FIRST
#define TBN_FIRST               (0U-700U)       // toolbar
#endif

#ifndef TCN_FIRST
#define TCN_FIRST               (0U-550U)       // tab control
#endif

#ifndef TRBN_FIRST
#define TRBN_FIRST              (0U-1501U)       // trackbar
#endif

#ifndef TTN_FIRST
#define TTN_FIRST               (0U-520U)       // tooltips
#endif

#ifndef TVN_FIRST
#define TVN_FIRST               (0U-400U)       // treeview
#endif

#ifndef UDN_FIRST
#define UDN_FIRST               (0U-721U)        // updown
#endif

#ifndef WMN_FIRST
#define WMN_FIRST               (0U-1000U)
#endif

static const std::map<unsigned, std::string> windowsMessageNames
{
#include "WindowsMessages.h"
};

static const std::map<WORD, std::string> virtualKeyNames
{
#include "WindowsKeyCodes.h"
};

std::string windowsMessageName(UINT msg, WPARAM wParam, LPARAM lParam)
{
  std::ostringstream oss{};

  if (auto it{windowsMessageNames.find(msg)}; it != windowsMessageNames.end())
  {
    oss << it->second;
  }
  else
  {
    if (WM_APP <= msg)
    {
      oss << "WM_APP+0x" << std::hex << (msg - WM_APP);
    }
    else if (WM_USER <= msg)
    {
      oss << "WM_USER+0x" << std::hex << (msg - WM_USER);
    }
    else
    {
      oss << "WM_0x" << std::hex << msg;
    }
  }

  if (wParam && (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP || msg==WM_KEYDOWN || msg == WM_KEYUP))
  {
    const WORD vkCode{LOWORD(wParam)};
    if (('0' <= vkCode && vkCode <= '9') || ('A' <= vkCode && vkCode <= 'Z'))
    {
      oss << " (\"" << static_cast<char>(vkCode) << "\")";
    }
    else if (auto it{virtualKeyNames.find(vkCode)}; it != virtualKeyNames.end())
    {
      oss << " (" << it->second << ")";
    }
    else
    {
      oss << " (VK_0x" << std::hex << vkCode << ")";
    }

    const WORD keyFlags{HIWORD(lParam)};
    if (keyFlags & KF_ALTDOWN)  { oss << " ALT"; }
    if (keyFlags & KF_REPEAT)   { oss << " REPEAT"; }
    if (keyFlags & KF_EXTENDED) { oss << " EXTENDED"; }
    if (keyFlags & KF_DLGMODE)  { oss << " DLGMODE"; }
    if (keyFlags & KF_MENUMODE) { oss << " MENUMODE"; }
  }

  return oss.str();
}
}
