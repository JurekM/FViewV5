// RecentFiles.cpp
#include "RecentFiles.h"

#include <algorithm>

namespace fview
{

void addRecentFile(std::vector<std::string>& recentFiles, const std::string& utf8Path)
{
  // Remove any existing copy first so the path bubbles to the front rather than
  // appearing twice.
  if (auto found{std::find(recentFiles.begin(), recentFiles.end(), utf8Path)};
      found != recentFiles.end())
  {
    recentFiles.erase(found);
  }
  recentFiles.insert(recentFiles.begin(), utf8Path);

  if (MAX_SAVED_RECENT_FILES < recentFiles.size())
  {
    recentFiles.resize(MAX_SAVED_RECENT_FILES);
  }
}

}  // namespace fview
