// SelectionState.h (gui shim)
// The selection state template lives in common/SelectionState.h as
// fview::SelectionStateT<CharT>. This header binds the Windows GUI to the
// UTF-16 instantiation under the original unqualified names, so existing gui
// code and tests keep compiling unchanged.

#pragma once

#include <SelectionState.h>  // common — angle form skips this directory

/// @brief A single endpoint of a text selection, in content space.
using SelectionPoint = fview::SelectionPoint;

/// @brief The GUI's selection state: UTF-16 committed text
using SelectionState = fview::SelectionStateT<wchar_t>;
