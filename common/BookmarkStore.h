// BookmarkStore.h
#pragma once
#include "Bookmarks.h"
#include <filesystem>
#include <functional>
#include <string>

namespace fview
{

/// @brief Extends Bookmarks with file-backed persistence.
///
/// A single bookmarks file stores offsets for many source files, keyed by source file path.
/// setFile() selects which source file's bookmarks are active and loads them immediately.
/// Mutations call onModified(), which writes back to the bookmarks file when persistence
/// is enabled.
///
/// Concrete subclasses supply the I/O strategy via read() and update():
///   - WinBookmarkStore  — exclusive-lock file I/O (Win32 SHARE_NONE)
///   - StdBookmarkStore  — standard library file I/O (testing / non-Windows)
class BookmarkStore : public Bookmarks
{
public:
  /// @brief Select the active source file and load its bookmarks.
  /// Clears any existing bookmarks and disables persistence before loading,
  /// so that the load itself does not trigger a save.
  /// @param filePath         Path to the source file (used as the storage key).
  /// @param bookmarksFilePath Path to the shared bookmarks file.
  void setFile(const std::filesystem::path& filePath,
               const std::filesystem::path& bookmarksFilePath);

  /// @brief Enable or disable auto-save on mutation.
  /// Disabling persistence immediately erases this file's entry from the bookmarks file.
  void setPersistence(bool enabled);

  /// @return true if mutations are currently written back to disk.
  [[nodiscard]] bool isPersistenceEnabled() const { return _persistenceEnabled; }

protected:
  /// @brief Saves to disk after each mutation when persistence is enabled.
  void onModified() override;

  /// @brief Read the entire bookmarks file as a string. Called by load() and doSave().
  [[nodiscard]] virtual std::string read() const = 0;

  /// @brief Apply @p transform to the current file content and write the result back.
  /// Implementations must hold an appropriate lock for the duration of the call.
  virtual void update(const std::function<std::string(std::string)>& transform) = 0;

  std::filesystem::path _bookmarksFilePath{};

private:
  void load();
  void doSave(bool forceEmpty = false);

  std::filesystem::path _filePath{};
  bool _persistenceEnabled{false};
};

} // namespace fview
