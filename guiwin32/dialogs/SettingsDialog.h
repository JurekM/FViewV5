// SettingsDialog.h
#pragma once
#include <windows.h>
#include <filesystem>
#include <functional>
#include <memory>
#include "Settings.h"

class FormattingTab;
class DisplayTab;
class PrintTab;
class GeneralTab;

/// @brief Settings dialog — four tabs: Display, Print, Formatting, General
class SettingsDialog
{
public:
  /// @brief Run Page Setup owned by @p owner, and report the page attributes it left.
  /// @details Returns the settings unchanged when the user cancels, so the caller has one
  ///          thing to do with the result either way. The dialog does not run Page Setup
  ///          itself: MainWindow owns the session page attributes and the save point.
  struct PageResult
  {
    fview::SheetLayout page{};
    fview::PrinterSettings printer{};
  };
  using PageSetupHandler = std::function<PageResult(HWND owner)>;

  /// @brief Where the scheme picker lists from, and where a scheme that will not load is
  ///        reported: MainWindow's status line, as every other outcome is (no message boxes).
  struct SchemeHost
  {
    std::filesystem::path folder{};
    std::function<void(const std::string& message)> report{};
  };

  static bool show(HWND parent, fview::Settings& settings, PageSetupHandler pageSetup,
                   SchemeHost schemes);

private:
  SettingsDialog(fview::Settings& settings, PageSetupHandler pageSetup, SchemeHost schemes);

  static INT_PTR CALLBACK dialogProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

  void onInitDialog(HWND hwnd);
  void onCommand(WPARAM wp, LPARAM lp);
  void onNotify(NMHDR* nmhdr);
  void onOK();
  void onCancel();

  void initTabs();
  void switchTab(int index);

  void applyControlsToSettings();

  HWND _hwnd{nullptr};
  HWND _tabControl{nullptr};

  std::unique_ptr<DisplayTab>    _displayTab{};
  std::unique_ptr<PrintTab>      _printTab{};
  std::unique_ptr<FormattingTab> _formattingTab{};
  std::unique_ptr<GeneralTab>    _generalTab{};

  fview::Settings& _settings;
  fview::Settings  _workingCopy{};
  PageSetupHandler _pageSetup{};
  SchemeHost       _schemes{};
};
