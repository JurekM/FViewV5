// BookmarkStore.cpp
#include "BookmarkStore.h"
#include <map>
#include <sstream>

namespace fview
{

namespace
{
std::map<std::string, std::set<uint64_t>> parseAllEntries(const std::string& content)
{
  std::map<std::string, std::set<uint64_t>> result;
  std::istringstream stream{content};
  std::string currentKey;
  std::string line;
  while (std::getline(stream, line))
  {
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())) != 0)
    {
      line.pop_back();
    }
    if (line.empty())
    {
      // Do nothing, skip empty lines.
    }
    else if (std::isspace(static_cast<unsigned char>(line[0])) != 0)
    {
      if (!currentKey.empty())
      {
        try
        {
          result[currentKey].insert(std::stoull(line));
        }
        catch (...)  // NOLINT(bugprone-empty-catch): the comment says why
        {
          // Ignore lines that are not valid offsets.
        }
      }
    }
    else
    {
      currentKey = line;
    }
  }
  return result;
}

std::string serializeAllEntries(const std::map<std::string, std::set<uint64_t>>& entries)
{
  std::ostringstream out;
  out.imbue(std::locale::classic());
  for (const auto& [key, offsets] : entries)
  {
    out << key << '\n';
    for (const uint64_t offset : offsets)
    {
      out << "  " << offset << '\n';
    }
  }
  return out.str();
}

} // namespace

void BookmarkStore::setFile(const std::filesystem::path& filePath,
                            const std::filesystem::path& bookmarksFilePath)
{
  _filePath = filePath;
  _bookmarksFilePath = bookmarksFilePath;
  _persistenceEnabled = false;  // suppress doSave during clear() and load()
  clear();
  load();
}

void BookmarkStore::onModified()
{
  if (_persistenceEnabled)
  {
    doSave();
  }
}

void BookmarkStore::load()
{
  const std::string content{read()};
  if (content.empty())
  {
    return;
  }

  const std::string targetKey{_filePath.string()};
  const auto entries{parseAllEntries(content)};
  const auto iter{entries.find(targetKey)};
  if (iter == entries.end())
  {
    return;
  }

  for (const uint64_t offset : iter->second)
  {
    set(offset);
  }
  _persistenceEnabled = true;
}

void BookmarkStore::doSave(bool forceEmpty)
{
  if (_bookmarksFilePath.empty())
  {
    return;
  }
  const std::string key{_filePath.string()};

  auto applyEdits{[&](const std::string& content)
  {
    auto entries{parseAllEntries(content)};

    if (forceEmpty || count() == 0)
    {
      entries.erase(key);
    }
    else
    {
      std::set<uint64_t> offsets;
      for (auto [cur, ok]{first()}; ok; )
      {
        offsets.insert(cur);
        auto [off, wrapped]{next(cur)};
        if (wrapped)
        {
          break;
        }
        cur = off;
      }
      entries[key] = std::move(offsets);
    }
    return serializeAllEntries(entries);
  }};

  // The derived class is responsible for holding an appropriate lock for the entire duration of
  // this call, so we can be sure that the file content does not change between our read and write.
  update(applyEdits);
}

void BookmarkStore::setPersistence(bool enabled)
{
  if (_persistenceEnabled == enabled)
  {
    return;
  }
  _persistenceEnabled = enabled;
  // forceEmpty=true when disabling → erases file entry
  doSave(!enabled);
}

} // namespace fview
