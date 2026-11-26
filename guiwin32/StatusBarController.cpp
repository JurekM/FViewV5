#include "StatusBarController.h"
#include "DpiScale.h"
#include "Helpers.h"
#include <commctrl.h>

namespace
{
// Room a fixed part needs around its text: the part's border and the control's inset on
// both sides. 96-DPI design pixels, scaled at layout time.
constexpr int PART_FRAME_96{12};
}  // namespace

bool StatusBarController::create(HINSTANCE hInstance, HWND hwndParent)
{
  _hwndParent = hwndParent;

  _hwndStatusBar = CreateWindowExW(
    0,
    STATUSCLASSNAME,
    nullptr,
    WS_CHILD | WS_VISIBLE,
    0, 0, 0, 0,
    hwndParent,
    nullptr,
    hInstance,
    nullptr
  );

  if (!_hwndStatusBar)
  {
    return false;
  }

  updateParts();
  setMessage(fview::m2w(fview::readyMessage()));
  update(fview::StatusData{});

  return true;
}

void StatusBarController::onParentResize()
{
  if (_hwndStatusBar)
  {
    SendMessage(_hwndStatusBar, WM_SIZE, 0, 0);
    updateParts();
  }
}

int StatusBarController::getHeight() const
{
  if (!_hwndStatusBar)
  {
    return 0;
  }

  RECT statusRect;
  GetClientRect(_hwndStatusBar, &statusRect);
  return statusRect.bottom - statusRect.top;
}

int StatusBarController::textWidth(const std::string& text) const
{
  if (!_hwndStatusBar)
  {
    return 0;
  }
  HDC hdc{GetDC(_hwndStatusBar)};
  const auto font{reinterpret_cast<HFONT>(SendMessage(_hwndStatusBar, WM_GETFONT, 0, 0))};
  const HGDIOBJ previous{font != nullptr ? SelectObject(hdc, font) : nullptr};
  const std::wstring wide{fview::m2w(text)};
  SIZE size{};
  GetTextExtentPoint32W(hdc, wide.c_str(), static_cast<int>(wide.size()), &size);
  if (previous != nullptr)
  {
    SelectObject(hdc, previous);
  }
  ReleaseDC(_hwndStatusBar, hdc);
  return size.cx;
}

int StatusBarController::messageWidth() const
{
  RECT part{};
  if (!_hwndStatusBar || !SendMessage(_hwndStatusBar, SB_GETRECT, 0, reinterpret_cast<LPARAM>(&part)))
  {
    return 0;
  }
  return (part.right - part.left) - DpiScale::of(_hwndParent).px(PART_FRAME_96);
}

void StatusBarController::updateParts()
{
  if (!_hwndStatusBar)
  {
    return;
  }

  RECT rcClient;
  GetClientRect(_hwndParent, &rcClient);

  // Each fixed part is measured from the widest text it can show, in the status bar's font,
  // so it fits at any scale and never changes width as its text does. Runs on every layout,
  // which a DPI change triggers, so the widths follow a move between monitors. Right edges,
  // working from the right; the message part takes what is left.
  const DpiScale scale{DpiScale::of(_hwndParent)};
  const int frame{scale.px(PART_FRAME_96)};
  const fview::TextWidth measure{[this](const std::string& text) { return textWidth(text); }};
  int rightEdges[fview::STATUS_PART_COUNT]{};
  // A scroll bar's width left blank at the right: Windows 11 rounds the window's corner,
  // which cut the last part's text off; Linux leaves the same space.
  int rightEdge{rcClient.right - GetSystemMetricsForDpi(SM_CXVSCROLL, scale.dpi)};
  for (size_t i{fview::STATUS_PART_COUNT - 1}; 0 < i; --i)
  {
    rightEdges[i] = rightEdge;
    rightEdge -= fview::statusPartTextWidth(static_cast<fview::StatusPart>(i), measure) + frame;
  }
  rightEdges[static_cast<size_t>(fview::StatusPart::Message)] = rightEdge;

  SendMessage(_hwndStatusBar, SB_SETPARTS, fview::STATUS_PART_COUNT, reinterpret_cast<LPARAM>(rightEdges));
}

void StatusBarController::setMessage(const std::wstring& message)
{
  if (_hwndStatusBar)
  {
    SendMessage(_hwndStatusBar, SB_SETTEXT, static_cast<WPARAM>(fview::StatusPart::Message),
                reinterpret_cast<LPARAM>(message.c_str()));
  }
}

void StatusBarController::update(const fview::StatusData& data)
{
  if (!_hwndStatusBar)
  {
    return;
  }

  const fview::StatusTexts texts{fview::statusTexts(data)};
  for (size_t i{0}; i < fview::STATUS_PART_COUNT; ++i)
  {
    if (static_cast<fview::StatusPart>(i) != fview::StatusPart::Message)
    {
      const std::wstring text{fview::m2w(texts[i])};
      SendMessage(_hwndStatusBar, SB_SETTEXT, i, reinterpret_cast<LPARAM>(text.c_str()));
    }
  }
}
