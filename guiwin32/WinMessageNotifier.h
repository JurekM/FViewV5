// Win32 adapter for the portable WorkerNotifier seam: maps NotifyEvent values
// back onto the existing WM_USER_* messages so window procedures are unchanged.

#pragma once

#include <windows.h>

#include "WorkerNotifier.h"
#include "messages.h"

class WinMessageNotifier : public fview::WorkerNotifier
{
public:
  void setTarget(HWND hwnd)
  {
    _hwnd = hwnd;
  }

  void notify(fview::NotifyEvent event, uint64_t first = 0, uint64_t second = 0, void* payload = nullptr) override
  {
    if (_hwnd == nullptr)
    {
      return;  // matches posting before setNotifyWindow: silently dropped
    }

    const UINT message{toMessage(event)};
    const WPARAM wParam{static_cast<WPARAM>(first)};
    const LPARAM lParam{payload != nullptr ? reinterpret_cast<LPARAM>(payload) : static_cast<LPARAM>(second)};
    PostMessage(_hwnd, message, wParam, lParam);
  }

private:
  static UINT toMessage(fview::NotifyEvent event)
  {
    switch (event)
    {
      case fview::NotifyEvent::FileOpened:
        return WM_USER_FILE_OPENED;
      case fview::NotifyEvent::DataReady:
        return WM_USER_DATA_READY;
      case fview::NotifyEvent::Error:
        return WM_USER_ERROR;
      case fview::NotifyEvent::FindResult:
        return WM_USER_FIND_RESULT;
      case fview::NotifyEvent::FindNotFound:
        return WM_USER_FIND_NOT_FOUND;
      case fview::NotifyEvent::FindAllResult:
        return WM_USER_FIND_ALL_RESULT;
      case fview::NotifyEvent::FindProgress:
        return WM_USER_FIND_PROGRESS;
      case fview::NotifyEvent::StartResolved:
        return WM_USER_START_RESOLVED;
      case fview::NotifyEvent::ExportProgress:
        return WM_USER_EXPORT_PROGRESS;
      case fview::NotifyEvent::ExportDone:
        return WM_USER_EXPORT_DONE;
      case fview::NotifyEvent::PrintProgress:
        return WM_USER_PRINT_PROGRESS;
      case fview::NotifyEvent::PrintFinalizing:
        return WM_USER_PRINT_FINALIZING;
      case fview::NotifyEvent::PrintDone:
        return WM_USER_PRINT_DONE;
    }
    return WM_NULL;
  }

  HWND _hwnd{nullptr};
};
