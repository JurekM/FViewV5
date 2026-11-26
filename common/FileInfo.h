#pragma once

#include <string>
#include <cstdint>

namespace fview
{
struct FileInfo
{
  uint64_t fileSize{0};
  bool exists{false};
  std::string errorMessage{};

  FileInfo() = default;

  FileInfo(uint64_t size, bool fileExists, std::string error = "")
    : fileSize(size), exists(fileExists), errorMessage(std::move(error))
  {}
};
}