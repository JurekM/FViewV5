#include <gtest/gtest.h>
#include "StdBookmarkStore.h"
#include <filesystem>
#include <fstream>
#include <vector>

using namespace fview;

namespace
{
void writeBookmarksFile(const std::filesystem::path& path, const std::string& content)
{
  std::ofstream f{path};
  f << content;
}
}  // namespace

TEST(BookmarkStoreTests, Toggle_AddsBookmark)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  EXPECT_TRUE(store.isBookmarked(100, 200));
  EXPECT_EQ(store.count(), 1U);
}

TEST(BookmarkStoreTests, Toggle_RemovesExactMatch)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  store.toggle(100, 200);
  EXPECT_FALSE(store.isBookmarked(100, 200));
  EXPECT_EQ(store.count(), 0U);
}

TEST(BookmarkStoreTests, Toggle_ErasesOffsetWithinRange)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  store.toggle(90, 150);          // 100 is inside [90,150) → erase
  EXPECT_FALSE(store.isBookmarked(90, 200));
  EXPECT_EQ(store.count(), 0U);
}

TEST(BookmarkStoreTests, Toggle_AddsWhenNoMatchInRange)
{
  StdBookmarkStore store;
  store.toggle(100, 200);         // inserts 100
  store.toggle(300, 400);         // 100 not in [300,400) → inserts 300
  EXPECT_TRUE(store.isBookmarked(100, 101));
  EXPECT_TRUE(store.isBookmarked(300, 301));
  EXPECT_EQ(store.count(), 2U);
}

TEST(BookmarkStoreTests, IsBookmarked_OffsetWithinRange)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  EXPECT_TRUE(store.isBookmarked(90, 150));   // 100 in [90,150)
  EXPECT_TRUE(store.isBookmarked(100, 200));  // exact range
  EXPECT_FALSE(store.isBookmarked(101, 200)); // 100 not in [101,200)
  EXPECT_FALSE(store.isBookmarked(50, 100));  // 100 not in [50,100) — exclusive end
}

TEST(BookmarkStoreTests, Clear_RemovesAll)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  store.toggle(300, 400);
  store.clear();
  EXPECT_EQ(store.count(), 0U);
  EXPECT_FALSE(store.isBookmarked(100, 200));
}

TEST(BookmarkStoreTests, Next_ReturnsNextBookmark)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  store.toggle(300, 400);
  auto [offset, wrapped] = store.next(200); // strictly after 200 → 300
  EXPECT_EQ(offset, 300U);
  EXPECT_FALSE(wrapped);
}

TEST(BookmarkStoreTests, Next_WrapsAround)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  store.toggle(300, 400);
  auto [offset, wrapped] = store.next(300); // nothing after 300 → wrap to 100
  EXPECT_EQ(offset, 100U);
  EXPECT_TRUE(wrapped);
}

TEST(BookmarkStoreTests, Next_ReturnsMaxWhenEmpty)
{
  const StdBookmarkStore store;
  auto [offset, wrapped] = store.next(0);
  EXPECT_EQ(offset, UINT64_MAX);
  EXPECT_FALSE(wrapped);
}

TEST(BookmarkStoreTests, Prev_ReturnsPrevBookmark)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  store.toggle(300, 400);
  auto [offset, wrapped] = store.prev(300); // strictly before 300 → 100
  EXPECT_EQ(offset, 100U);
  EXPECT_FALSE(wrapped);
}

TEST(BookmarkStoreTests, Prev_WrapsAround)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  store.toggle(300, 400);
  auto [offset, wrapped] = store.prev(100); // nothing before 100 → wrap to 300
  EXPECT_EQ(offset, 300U);
  EXPECT_TRUE(wrapped);
}

TEST(BookmarkStoreTests, Prev_ReturnsMaxWhenEmpty)
{
  const StdBookmarkStore store;
  auto [offset, wrapped] = store.prev(500);
  EXPECT_EQ(offset, UINT64_MAX);
  EXPECT_FALSE(wrapped);
}

TEST(BookmarkStoreTests, Next_SkipsBookmarkAtFromOffset)
{
  StdBookmarkStore store;
  store.toggle(100, 200);
  store.toggle(300, 400);
  auto [offset, wrapped] = store.next(99); // 99 < 100 → returns 100
  EXPECT_EQ(offset, 100U);
  EXPECT_FALSE(wrapped);
  auto [offset2, wrapped2] = store.next(100); // strictly > 100 → returns 300
  EXPECT_EQ(offset2, 300U);
  EXPECT_FALSE(wrapped2);
}

TEST(BookmarkStoreTests, Load_ReadsBookmarksForCorrectPath)
{
  auto bookmarksPath = std::filesystem::temp_directory_path() / L"bm_test1.txt";
  writeBookmarksFile(bookmarksPath,
    "C:\\logs\\server.log\n"
    "  1024\n"
    "  204800\n"
    "C:\\other\\file.log\n"
    "  512\n");

  StdBookmarkStore store;
  store.setFile(L"C:\\logs\\server.log", bookmarksPath);

  EXPECT_TRUE(store.isPersistenceEnabled());
  EXPECT_EQ(store.count(), 2U);
  EXPECT_TRUE(store.isBookmarked(1024, 1025));
  EXPECT_TRUE(store.isBookmarked(204800, 204801));
  EXPECT_FALSE(store.isBookmarked(512, 513));

  std::filesystem::remove(bookmarksPath);
}

TEST(BookmarkStoreTests, Load_PersistenceOffWhenNotInFile)
{
  auto bookmarksPath = std::filesystem::temp_directory_path() / L"bm_test2.txt";
  writeBookmarksFile(bookmarksPath, "C:\\other\\file.log\n  512\n");

  StdBookmarkStore store;
  store.setFile(L"C:\\logs\\new.log", bookmarksPath);

  EXPECT_FALSE(store.isPersistenceEnabled());
  EXPECT_EQ(store.count(), 0U);

  std::filesystem::remove(bookmarksPath);
}

TEST(BookmarkStoreTests, Save_PreservesOtherEntries)
{
  auto bookmarksPath = std::filesystem::temp_directory_path() / L"bm_test3.txt";
  writeBookmarksFile(bookmarksPath, "C:\\other\\file.log\n  512\n");

  StdBookmarkStore store;
  store.setFile(L"C:\\logs\\server.log", bookmarksPath);  // not found → OFF
  store.setPersistence(true);    // ON → writes empty entry (no change to file)
  store.toggle(1024, 2048);      // persistence ON → saves

  StdBookmarkStore bm2;
  bm2.setFile(L"C:\\other\\file.log", bookmarksPath);
  EXPECT_EQ(bm2.count(), 1U);
  EXPECT_TRUE(bm2.isBookmarked(512, 513));

  std::filesystem::remove(bookmarksPath);
}

TEST(BookmarkStoreTests, SetPersistenceFalse_RemovesFileEntry)
{
  auto bookmarksPath = std::filesystem::temp_directory_path() / L"bm_test4.txt";
  writeBookmarksFile(bookmarksPath, "C:\\logs\\server.log\n  1024\n");

  StdBookmarkStore store;
  store.setFile(L"C:\\logs\\server.log", bookmarksPath);
  EXPECT_TRUE(store.isPersistenceEnabled());

  store.setPersistence(false);

  EXPECT_FALSE(store.isPersistenceEnabled());
  EXPECT_EQ(store.count(), 1U);

  StdBookmarkStore bm2;
  bm2.setFile(L"C:\\logs\\server.log", bookmarksPath);
  EXPECT_FALSE(bm2.isPersistenceEnabled());
  EXPECT_EQ(bm2.count(), 0U);

  std::filesystem::remove(bookmarksPath);
}

TEST(BookmarkStoreTests, SetPersistenceTrue_WritesMemoryToFile)
{
  auto bookmarksPath = std::filesystem::temp_directory_path() / L"bm_test5.txt";
  std::filesystem::remove(bookmarksPath);

  StdBookmarkStore store;
  store.setFile(L"C:\\logs\\server.log", bookmarksPath);  // no file → OFF
  store.toggle(1024, 2048);
  store.toggle(5000, 6000);
  EXPECT_EQ(store.count(), 2U);

  store.setPersistence(true);

  StdBookmarkStore bm2;
  bm2.setFile(L"C:\\logs\\server.log", bookmarksPath);
  EXPECT_TRUE(bm2.isPersistenceEnabled());
  EXPECT_EQ(bm2.count(), 2U);
  EXPECT_TRUE(bm2.isBookmarked(1024, 1025));
  EXPECT_TRUE(bm2.isBookmarked(5000, 5001));

  std::filesystem::remove(bookmarksPath);
}

// The order a user actually takes: open a file with no saved
// bookmarks, tick Save Bookmarks while there are none, THEN bookmark a line, then reopen.
// SetPersistenceTrue_WritesMemoryToFile covers bookmarking first and ticking after; this
// covers the other order, where the tick's own save has nothing to write.
TEST(BookmarkStoreTests, PersistenceOnFirst_ThenToggle_SurvivesReopen)
{
  auto bookmarksPath = std::filesystem::temp_directory_path() / L"bm_test6.txt";
  std::filesystem::remove(bookmarksPath);

  {
    StdBookmarkStore store;
    store.setFile(L"./README.md", bookmarksPath);
    ASSERT_FALSE(store.isPersistenceEnabled());
    store.setPersistence(true);
    store.toggle(100, 200);
  }

  StdBookmarkStore reopened;
  reopened.setFile(L"./README.md", bookmarksPath);
  EXPECT_TRUE(reopened.isPersistenceEnabled());
  EXPECT_EQ(reopened.count(), 1U);

  std::filesystem::remove(bookmarksPath);
}

// Mark All only adds: lines already marked -- at any offset within them -- are
// left alone, nothing is removed, and the store is told once, not once per line.
TEST(BookmarkStoreTests, AddLines_AddsOnlyUnmarkedLines_AndNotifiesOnce)
{
  struct CountingBookmarks : Bookmarks
  {
    int modified{0};
    void onModified() override { ++modified; }
  };
  CountingBookmarks bookmarks;
  bookmarks.toggle(150, 200);  // a line marked at an offset inside it, as Ctrl+click can
  bookmarks.modified = 0;

  const std::vector<std::pair<uint64_t, uint64_t>> english{{100, 200}, {300, 400}};
  EXPECT_EQ(1U, bookmarks.addLines(english));
  EXPECT_EQ(1, bookmarks.modified);
  EXPECT_EQ(2U, bookmarks.count()) << "the line already marked keeps its one bookmark";

  // "French": one line in common with "English", one new. The common line stays marked --
  // toggling, the old rule, would have unmarked it.
  const std::vector<std::pair<uint64_t, uint64_t>> french{{300, 400}, {500, 600}};
  EXPECT_EQ(1U, bookmarks.addLines(french));
  EXPECT_TRUE(bookmarks.isBookmarked(300, 400));
  EXPECT_EQ(3U, bookmarks.count());

  // The same query again changes nothing, and says nothing changed.
  bookmarks.modified = 0;
  EXPECT_EQ(0U, bookmarks.addLines(french));
  EXPECT_EQ(0, bookmarks.modified);
  EXPECT_EQ(3U, bookmarks.count());
}

// With persistence on, a Mark All reaches the bookmarks file: set() alone never did.
TEST(BookmarkStoreTests, AddLines_IsSavedWhenPersistenceIsOn)
{
  auto bookmarksPath = std::filesystem::temp_directory_path() / L"bm_test_addlines.txt";
  writeBookmarksFile(bookmarksPath, "");

  StdBookmarkStore store;
  store.setFile(L"C:\\logs\\server.log", bookmarksPath);
  store.setPersistence(true);
  const std::vector<std::pair<uint64_t, uint64_t>> lines{{1024, 2048}, {4096, 5000}};
  EXPECT_EQ(2U, store.addLines(lines));

  StdBookmarkStore reread;
  reread.setFile(L"C:\\logs\\server.log", bookmarksPath);
  EXPECT_EQ(2U, reread.count());
  EXPECT_TRUE(reread.isBookmarked(4096, 5000));

  std::filesystem::remove(bookmarksPath);
}

TEST(BookmarkStoreTests, FirstAndLast_TheEnds_OrNothing)
{
  Bookmarks bookmarks{};
  EXPECT_FALSE(bookmarks.first().second);
  EXPECT_FALSE(bookmarks.last().second);

  (void)bookmarks.set(500);
  (void)bookmarks.set(20);
  (void)bookmarks.set(90);
  EXPECT_EQ(bookmarks.first(), std::pair(uint64_t{20}, true));
  EXPECT_EQ(bookmarks.last(), std::pair(uint64_t{500}, true));
}
