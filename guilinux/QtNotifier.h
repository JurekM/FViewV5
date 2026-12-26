// QtNotifier.h
// Qt adapter for the portable worker→GUI notification seam.
//
// Background components (DataProviderT, SearchWorker, jobs) call notify() from
// their worker threads. The adapter re-emits the event as a Qt signal; connect
// it to the GUI-side dispatch slot with Qt::QueuedConnection so the slot always
// runs on the GUI thread — the exact PostMessage semantics the Win32 GUI gets
// from WinMessageNotifier.

#pragma once

#include <QObject>

#include <WorkerNotifier.h>

class QtNotifier : public QObject, public fview::WorkerNotifier
{
  Q_OBJECT

public:
  explicit QtNotifier(QObject* parent = nullptr)
    : QObject{parent}
  {}

  void notify(fview::NotifyEvent event, uint64_t first, uint64_t second, void* payload) override
  {
    emit notified(static_cast<int>(event), static_cast<quint64>(first),
                  static_cast<quint64>(second), payload);
  }

signals:
  // Heap payload ownership (FindResult / FindAllResult) transfers to the
  // receiving slot, which must delete it after use or when stale.
  void notified(int event, quint64 first, quint64 second, void* payload);
};
