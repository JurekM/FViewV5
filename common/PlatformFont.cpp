#include "PlatformFont.h"

namespace fview::style
{

std::vector<std::string> defaultFontFamilyChain()
{
#ifdef _WIN32
  return {"Consolas", "Courier New"};
#else
  return {"DejaVu Sans Mono", "Liberation Mono", "monospace"};
#endif
}

}  // namespace fview::style
