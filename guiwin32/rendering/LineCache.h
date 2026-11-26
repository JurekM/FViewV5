// LineCache.h (gui shim)
// The cache implementation lives in common/LineCache.h as the shared template
// fview::LineCache<CharT>. This header binds the Windows GUI to the UTF-16
// instantiation under the original unqualified names, so existing gui code
// and tests keep compiling unchanged.

#pragma once

#include <LineCache.h>  // common/LineCache.h — angle form skips this directory
#include "FormattedDataWide.h"

// Use GUI's FormattedBlockWide type (UTF-16)
using fview::FormattedBlockWidePtr;
using fview::FormattedBlockWide;
using fview::LineDescriptorWide;
using fview::FormattedLineWide;
using fview::ByteRange;

// The GUI's cache: UTF-16 blocks (explicitly instantiated in common/LineCache.cpp)
using LineCache = fview::LineCacheT<wchar_t>;
