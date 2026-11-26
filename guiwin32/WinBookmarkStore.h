#pragma once
#include "BookmarkStore.h"

class WinBookmarkStore : public fview::BookmarkStore
{
protected:
  [[nodiscard]] std::string read() const override;
  void update(const std::function<std::string(std::string)>& transform) override;
};
