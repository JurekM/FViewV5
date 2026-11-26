#pragma once
#include "BookmarkStore.h"
#include <fstream>
#include <iterator>

namespace fview
{

// Non-locking BookmarkStore for single-instance use and testing.
// update() is not atomic: concurrent writers can corrupt the file.
class StdBookmarkStore : public BookmarkStore
{
protected:
  [[nodiscard]] std::string read() const override
  {
    std::ifstream file{_bookmarksFilePath};
    if (!file)
    {
      return {};
    }
    return {std::istreambuf_iterator<char>{file}, {}};
  }

  void update(const std::function<std::string(std::string)>& transform) override
  {
    const std::string newContent{transform(read())};
    std::ofstream file{_bookmarksFilePath};
    file << newContent;
  }
};

} // namespace fview
