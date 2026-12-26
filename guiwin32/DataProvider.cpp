// DataProvider.cpp
// Win32 adapter implementation — string conversion at the boundary only.

#include "DataProvider.h"
#include "Helpers.h"

DataProvider::DataProvider() = default;

void DataProvider::setNotifyWindow(HWND hWnd)
{
  _notifier.setTarget(hWnd);
  _core.setNotifier(&_notifier);
}

void DataProvider::setFormatter(const std::string& name, const fview::FormatterOptions& options)
{
  _core.setFormatter(name, options);
}

void DataProvider::openFile(const std::wstring& filePath, const DataRequest& request)
{
  _core.openFile(fview::w2m(filePath), toCore(request));
}

void DataProvider::requestData(const DataRequest& request)
{
  _core.requestData(toCore(request));
}

DataProvider::FileMetadata DataProvider::getFileMetadata() const
{
  const auto metadata{_core.getFileMetadata()};
  return {.fileSize = metadata.fileSize, .filePath = fview::m2w(metadata.filePath),
          .message = fview::m2w(metadata.message), .isValid = metadata.isValid};
}

DataProvider::DataResult DataProvider::getData()
{
  return {std::move(_core.getData().blocks)};
}

std::wstring DataProvider::getLastError() const
{
  return fview::m2w(_core.getLastError());
}

void DataProvider::shutdown()
{
  _core.shutdown();
}

DataProvider::Core::DataRequest DataProvider::toCore(const DataRequest& request)
{
  return {.position = request.position, .lines = request.lines, .bytes = request.bytes,
          .direction = request.direction};
}
