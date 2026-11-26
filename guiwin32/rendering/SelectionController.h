// SelectionController.h (gui shim)
// The drag/click selection state machine lives in common/SelectionController.h
// as fview::SelectionControllerT<CharT>. This header binds the Windows GUI to
// the UTF-16 instantiation under the original unqualified name.

#pragma once

#include <SelectionController.h>  // common — angle form skips this directory
#include "SelectionState.h"

using SelectionController = fview::SelectionControllerT<wchar_t>;
