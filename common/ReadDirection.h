#pragma once

namespace fview
{

/// @brief Direction mode for a data read request
enum class ReadDirection
{
  Forward,          ///< Read forward from position (normal case)
  Backward,         ///< Read one chunk ending at position (scroll-up / GoToBottom context)
  BackThenForward,  ///< Read one chunk backward for context, then continue forward (GoTo offset)
};

} // namespace fview
