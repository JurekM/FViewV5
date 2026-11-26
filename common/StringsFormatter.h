#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include "Formatter.h"
#include "FormatterOptionsImpl.h"

namespace fview
{

class StringsFormatter : public Formatter
{
public:
  StringsFormatter() = default;
  ~StringsFormatter() override = default;

  StringsFormatter(const StringsFormatter&) = delete;
  StringsFormatter& operator=(const StringsFormatter&) = delete;
  StringsFormatter(StringsFormatter&&) = default;
  StringsFormatter& operator=(StringsFormatter&&) = default;

  bool initialize(const ProcessingRequest& request) override;
  FormattedBlockList format(const ChunkPtr& chunk) override;
  [[nodiscard]] FormatterOptions getOptions() const override;
  void setOptions(const FormatterOptions& options) override;

private:
  /// @brief Typed, single-source-of-truth storage for this formatter's options
  /// (clamped on setOptions). See PlainTextFormatter::Settings for the rationale.
  struct Settings
  {
    int  minLength{4};
    bool wrap{false};
    int  width{80};
    bool autowrap{false};
    int  autowidth{80};
  };
  Settings _settings{};

  static constexpr int MIN_LENGTH_FLOOR = 1;
  static constexpr int WIDTH_FLOOR      = 10;

  /// Autowrap with width 0 is autowrap not yet measured, and does not count.
  [[nodiscard]] bool isAutowrapActive() const { return _settings.autowrap && 0 < _settings.autowidth; }
  [[nodiscard]] bool isWrapActive()   const { return isAutowrapActive() || _settings.wrap; }
  [[nodiscard]] int  effectiveWidth() const { return isAutowrapActive() ? _settings.autowidth : _settings.width; }

  [[nodiscard]] static size_t hardWrapThreshold(size_t chunkSize)
  {
    return (std::max)(size_t{4096}, chunkSize / 10);
  }
};

} // namespace fview
