// RecentFilesTests.cpp
// The most-recently-used list policy (common/RecentFiles.h). Moved out of
// guiwin32/MenuController so both GUIs share one definition rather than each
// carrying its own dedupe/promote/cap rules — the Qt MRU is the
// second consumer, and a second copy of this would drift.

#include <gtest/gtest.h>

#include "RecentFiles.h"

using fview::addRecentFile;
using Paths = std::vector<std::string>;

TEST(RecentFilesTests, AddingToAnEmptyListYieldsThatOnePath)
{
  Paths recent;
  addRecentFile(recent, "/tmp/a.txt");
  EXPECT_EQ(recent, Paths{"/tmp/a.txt"});
}

TEST(RecentFilesTests, TheNewestPathGoesToTheFront)
{
  Paths recent;
  addRecentFile(recent, "/tmp/a.txt");
  addRecentFile(recent, "/tmp/b.txt");
  EXPECT_EQ(recent, (Paths{"/tmp/b.txt", "/tmp/a.txt"}));
}

// Re-opening a file promotes it instead of listing it twice — otherwise the
// list fills with one path and the cap evicts everything else.
TEST(RecentFilesTests, ReopeningAPathPromotesItWithoutDuplicating)
{
  Paths recent;
  addRecentFile(recent, "/tmp/a.txt");
  addRecentFile(recent, "/tmp/b.txt");
  addRecentFile(recent, "/tmp/c.txt");
  addRecentFile(recent, "/tmp/a.txt");
  EXPECT_EQ(recent, (Paths{"/tmp/a.txt", "/tmp/c.txt", "/tmp/b.txt"}));
}

// The stored list is deliberately longer than the menu: as missing paths are
// dropped on access, the surplus scrolls up into the visible entries.
TEST(RecentFilesTests, TheListIsCappedAtTheStoredMaximum)
{
  Paths recent;
  for (size_t index{0}; index < fview::MAX_SAVED_RECENT_FILES + 5; ++index)
  {
    addRecentFile(recent, "/tmp/file" + std::to_string(index) + ".txt");
  }

  ASSERT_EQ(recent.size(), fview::MAX_SAVED_RECENT_FILES);
  EXPECT_EQ(recent.front(),
            "/tmp/file" + std::to_string(fview::MAX_SAVED_RECENT_FILES + 4) + ".txt");
  // The oldest survivor: everything below it was pushed off the end.
  EXPECT_EQ(recent.back(), "/tmp/file5.txt");
}

// A promotion from beyond the cap must not grow the list past it.
TEST(RecentFilesTests, PromotingAnEntryKeepsTheListAtTheCap)
{
  Paths recent;
  for (size_t index{0}; index < fview::MAX_SAVED_RECENT_FILES; ++index)
  {
    addRecentFile(recent, "/tmp/file" + std::to_string(index) + ".txt");
  }
  ASSERT_EQ(recent.size(), fview::MAX_SAVED_RECENT_FILES);

  addRecentFile(recent, "/tmp/file0.txt");  // the oldest, promoted
  EXPECT_EQ(recent.size(), fview::MAX_SAVED_RECENT_FILES);
  EXPECT_EQ(recent.front(), "/tmp/file0.txt");
}
