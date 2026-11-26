#include "PrintHeaderText.h"

#include "Settings.h"

namespace fview
{

std::string expandPlaceholders(const std::string& text, const PlaceholderValues& values)
{
  std::string result{};
  result.reserve(text.size() * 2);

  for (size_t pos{0}; pos < text.size(); ++pos)
  {
    if (text[pos] == '{')
    {
      bool matched{false};

      // Try {filepath} (10 characters)
      if (text.compare(pos, 10, "{filepath}") == 0)
      {
        result += values.filePath;
        pos += 9;
        matched = true;
      }
      // Try {filename} (10 characters)
      else if (text.compare(pos, 10, "{filename}") == 0)
      {
        result += values.fileName;
        pos += 9;
        matched = true;
      }
      // Try {directory} (11 characters)
      else if (text.compare(pos, 11, "{directory}") == 0)
      {
        result += values.directory;
        pos += 10;
        matched = true;
      }
      // Try {date} (6 characters)
      else if (text.compare(pos, 6, "{date}") == 0)
      {
        result += values.date;
        pos += 5;
        matched = true;
      }
      // Try {time} (6 characters)
      else if (text.compare(pos, 6, "{time}") == 0)
      {
        result += values.time;
        pos += 5;
        matched = true;
      }
      // Try {page} (6 characters)
      else if (text.compare(pos, 6, "{page}") == 0)
      {
        result += std::to_string(values.page);
        pos += 5;
        matched = true;
      }
      // Try {pages} (7 characters)
      else if (text.compare(pos, 7, "{pages}") == 0)
      {
        result += (0 < values.totalPages ? std::to_string(values.totalPages) : std::string{"?"});
        pos += 6;
        matched = true;
      }

      if (!matched)
      {
        result += '{';
      }
    }
    else
    {
      result += text[pos];
    }
  }

  return result;
}

HeaderSections splitSections(const std::string& text)
{
  static constexpr const char* LEFT{"{LEFT}"};
  static constexpr const char* CENTER{"{CENTER}"};
  static constexpr const char* RIGHT{"{RIGHT}"};

  HeaderSections sections{};

  // Walk the string once, moving the destination as each marker is met. Text before
  // the first marker belongs to the left section.
  std::string* current{&sections.left};
  size_t pos{0};
  while (pos < text.size())
  {
    if (text.compare(pos, 6, LEFT) == 0)
    {
      current = &sections.left;
      pos += 6;
    }
    else if (text.compare(pos, 8, CENTER) == 0)
    {
      current = &sections.center;
      pos += 8;
    }
    else if (text.compare(pos, 7, RIGHT) == 0)
    {
      current = &sections.right;
      pos += 7;
    }
    else
    {
      *current += text[pos];
      ++pos;
    }
  }

  return sections;
}

bool needsPageCount(const BandText& header, const BandText& footer)
{
  auto usesIt = [](const BandText& band)
  {
    return band.show && band.text.find("{pages}") != std::string::npos;
  };
  return usesIt(header) || usesIt(footer);
}

}  // namespace fview
