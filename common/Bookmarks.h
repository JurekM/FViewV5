// Bookmarks.h
#pragma once
#include <cstdint>
#include <set>
#include <span>
#include <utility>

namespace fview
{

/// @brief Owns a set of bookmarked byte offsets and provides range-aware navigation.
///
/// Each bookmark is stored as the starting byte offset of the bookmarked line.
/// Lookup and navigation are range-based: a query for [lineStart, lineEnd) matches any
/// bookmark offset that falls within that range, so callers do not need to know the
/// exact stored offset.
///
/// Copying a Bookmarks value copies the bookmark set and is safe — the vtable pointer
/// is not copied, so the copy is always a plain Bookmarks regardless of the source's
/// dynamic type. BookmarkStore relies on this when passing a snapshot to PrintConfiguration.
///
/// Derived classes override onModified() to react to mutations (e.g. auto-save).
///
/// @note the pair `lineStart, lineEnd` should be ordered such that lineStart <= lineEnd.
///       If they are not, the call will still work but the behavior may be surprising and
///       is not guaranteed to be consistent across releases.
class Bookmarks
{
public:
  virtual ~Bookmarks() = default;

  /// @brief Remove all bookmarks.
  void clear();

  /// @brief Toggle the bookmark for the line spanning [lineStart, lineEnd).
  /// If any bookmark offset falls within that range it is removed; otherwise lineStart is inserted.
  void toggle(uint64_t lineStart, uint64_t lineEnd);

  /// @brief Unconditionally insert @p offset, does not remove any entries.
  /// Does not trigger onModified() at all, the caller is responsible for calling it if needed.
  /// @returns true if the bookmark was actually added, false if it already existed.
  bool set(uint64_t offset);

  /// @brief Bookmark every line in @p lines that is not bookmarked already; remove nothing.
  /// @details Mark All's add: a line already marked -- at any offset
  ///          within it, as isBookmarked() judges -- is left alone, so running the same
  ///          query twice changes nothing. onModified() runs once, and only if a line was
  ///          added, so a bookmarks file is written once per Mark All, not per line.
  /// @param lines [lineStart, lineEnd) of each line
  /// @returns how many lines were newly bookmarked
  size_t addLines(std::span<const std::pair<uint64_t, uint64_t>> lines);

  /// @brief Return true if any bookmark offset falls within [lineStart, lineEnd).
  [[nodiscard]] bool isBookmarked(uint64_t lineStart, uint64_t lineEnd) const;

  /// @brief Number of bookmarks currently stored.
  [[nodiscard]] size_t count() const { return _bookmarks.size(); }

  /// @brief Return the smallest bookmark offset.
  /// @return {offset, true} if at least one bookmark exists; {0, false} if the set is empty.
  [[nodiscard]] std::pair<uint64_t, bool> first() const;

  /// @brief Return the largest bookmark offset.
  /// @return {offset, true} if at least one bookmark exists; {0, false} if the set is empty.
  [[nodiscard]] std::pair<uint64_t, bool> last() const;

  /// @brief Return the bookmark after @p fromOffset, wrapping to the first bookmark if none follows.
  /// @return {offset, wrapped}. wrapped=true means the result is before fromOffset (wrap-around occurred).
  ///         Returns {UINT64_MAX, false} if the set is empty.
  [[nodiscard]] std::pair<uint64_t, bool> next(uint64_t fromOffset) const;

  /// @brief Return the bookmark before @p fromOffset, wrapping to the last bookmark if none precedes.
  /// @return {offset, wrapped}. wrapped=true means the result is after fromOffset (wrap-around occurred).
  ///         Returns {UINT64_MAX, false} if the set is empty.
  [[nodiscard]] std::pair<uint64_t, bool> prev(uint64_t fromOffset) const;

protected:
  /// @brief Called from toggle, clear, not called from set().
  /// @details This is intended for derived classes to handle changes: update UI, save, ...
  ///          The `set()` method is meant for bulk insert and `onModified` would make
  ///          no sense in that context.
  virtual void onModified()
  {
    // Do nothing by default, derived classes can override this to react to changes.
  }

private:
  std::set<uint64_t> _bookmarks{};
};

} // namespace fview
