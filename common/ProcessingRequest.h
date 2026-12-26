#pragma once

#include <string>

namespace fview
{
struct ProcessingRequest
{
  std::string filePath{};         // Path to input file
  uint64_t startOffset{0};         // Starting byte offset (0 for beginning)
  uint64_t bytesToProcess{0};      // Number of bytes to process (0 = entire file)
  std::string inputType{};        // "file", "http", etc.
  std::string formatType{};       // "text", "hex", etc.

  // Validation
  [[nodiscard]] std::pair<bool, std::string> validate() const
  {
    return filePath.empty() ? std::make_pair(false, "File path cannot be empty") :
      inputType.empty() ? std::make_pair(false, "Input type must be specified") :
      formatType.empty() ? std::make_pair(false, "Format type must be specified") :
      std::make_pair(true, "");
  }

  // Convenience constructors
  ProcessingRequest()
    : startOffset(0)
    , bytesToProcess(0)
  {}

  ProcessingRequest(std::string path, std::string input, std::string format)
    : filePath(std::move(path))
    , startOffset(0)
    , bytesToProcess(0)
    , inputType(std::move(input))
    , formatType(std::move(format))
  {}
};
}