// AppPathsTests.cpp
// Tests for the shared settings/bookmarks path resolver (common/AppPaths.h).
// The XDG directory logic takes an injected environment lookup, so the Linux
// branch is testable on every platform.

#include <gtest/gtest.h>
#include <AppPaths.h>

#include <map>
#include <optional>
#include <string>

namespace
{

fview::EnvLookup fakeEnv(std::map<std::string, std::string> values)
{
  return [values = std::move(values)](const char* name) -> std::optional<std::string>
  {
    if (auto iter{values.find(name)}; iter != values.end())
    {
      return iter->second;
    }
    return std::nullopt;
  };
}

}  // namespace

TEST(AppPathsTests, XdgConfigHomeSet_UsesXdgFviewDirectory)
{
  const auto dir{fview::configDirectory(fakeEnv({{"XDG_CONFIG_HOME", "/home/user/.myconfig"},
                                                 {"HOME", "/home/user"}}))};
  EXPECT_EQ(dir, std::filesystem::path{"/home/user/.myconfig"} / "fview");
}

TEST(AppPathsTests, XdgConfigHomeEmpty_FallsBackToHome)
{
  // Per the XDG spec an empty value counts as unset
  const auto dir{fview::configDirectory(fakeEnv({{"XDG_CONFIG_HOME", ""},
                                                 {"HOME", "/home/user"}}))};
  EXPECT_EQ(dir, std::filesystem::path{"/home/user"} / ".config" / "fview");
}

TEST(AppPathsTests, HomeOnly_UsesHomeDotConfigFview)
{
  const auto dir{fview::configDirectory(fakeEnv({{"HOME", "/home/user"}}))};
  EXPECT_EQ(dir, std::filesystem::path{"/home/user"} / ".config" / "fview");
}

TEST(AppPathsTests, NoEnvironment_ReturnsEmpty_CallerFallsBackToLocalFiles)
{
  const auto dir{fview::configDirectory(fakeEnv({}))};
  EXPECT_TRUE(dir.empty());
}

TEST(AppPathsTests, GetAppPaths_ReturnsNonEmptyFilePaths)
{
  const auto paths{fview::getAppPaths()};
  EXPECT_FALSE(paths.settingsFile.empty());
  EXPECT_FALSE(paths.bookmarksFile.empty());
  // Both files always sit in the same directory
  EXPECT_EQ(paths.settingsFile.parent_path(), paths.bookmarksFile.parent_path());
}
