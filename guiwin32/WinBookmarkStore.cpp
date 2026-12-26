#include "WinBookmarkStore.h"
#include <Windows.h>
#include <fstream>

std::string WinBookmarkStore::read() const
{
  std::ifstream file{_bookmarksFilePath};
  if (!file) { return {}; }
  return {std::istreambuf_iterator<char>{file}, {}};
}

void WinBookmarkStore::update(const std::function<std::string(std::string)>& transform)
{
  HANDLE hFile{CreateFileW(_bookmarksFilePath.c_str(),
    GENERIC_READ | GENERIC_WRITE,
    0,          // exclusive — other processes block during write
    nullptr,
    OPEN_ALWAYS,
    FILE_ATTRIBUTE_NORMAL,
    nullptr)};
  if (hFile == INVALID_HANDLE_VALUE) { return; }

  LARGE_INTEGER sz{};
  GetFileSizeEx(hFile, &sz);
  std::string content;
  if (0 < sz.QuadPart)
  {
    content.resize(static_cast<size_t>(sz.QuadPart));
    DWORD bytesRead{};
    ReadFile(hFile, content.data(), static_cast<DWORD>(content.size()), &bytesRead, nullptr);
  }

  std::string newContent{transform(std::move(content))};

  SetFilePointer(hFile, 0, nullptr, FILE_BEGIN);
  DWORD written{};
  WriteFile(hFile, newContent.data(), static_cast<DWORD>(newContent.size()), &written, nullptr);
  SetEndOfFile(hFile);
  CloseHandle(hFile);
}
