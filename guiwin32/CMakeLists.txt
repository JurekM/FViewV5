# GUI executable CMakeLists.txt
# Windows GUI using Win32 + Direct2D/DirectWrite

cmake_minimum_required(VERSION 3.20)

# GUI source files
set(GUI_SOURCES
  WinBookmarkStore.cpp
  ContentSearchController.cpp
  ContentWindow.cpp
  FindBar.cpp
  FontResolve.cpp
  ShellIntegration.cpp
  DataProvider.cpp
  Helpers.cpp
  MainWindow.cpp
  MenuController.cpp
  PageAttributes.cpp
  resource.rc
  StatusBarController.cpp
  WinMain.cpp
  dialogs/AboutDialog.rc
  dialogs/DialogFonts.cpp
  dialogs/DisplayTab.cpp
  dialogs/ExportDialog.cpp
  dialogs/ExportDialog.rc
  dialogs/FormattingTab.cpp
  dialogs/GeneralTab.cpp
  dialogs/GotoDialog.cpp
  dialogs/GotoDialog.rc
  dialogs/PrintTab.cpp
  dialogs/SettingsDialog.cpp
  dialogs/SettingsDialog.rc
  jobs/PrintElements.cpp
  jobs/PrintJob.cpp
  jobs/WinTestPage.cpp
  rendering/ContentRenderer.cpp
  rendering/DisplayStyle.cpp
  rendering/FormattedDataWide.cpp
  rendering/VirtualScrollView.cpp
)

set(GUI_HEADERS
  WinBookmarkStore.h
  CmdArgs.h
  ContentSearchController.h
  ContentWindow.h
  FindBar.h
  FontResolve.h
  ShellIntegration.h
  DataProvider.h
  Helpers.h
  MainWindow.h
  MenuController.h
  messages.h
  PageAttributes.h
  resource.h
  StatusBarController.h
  WindowsKeyCodes.h
  WindowsMessages.h
  WinMessageNotifier.h
  dialogs/DialogFonts.h
  dialogs/DisplayTab.h
  dialogs/ExportDialog.h
  dialogs/FormattingTab.h
  dialogs/GeneralTab.h
  dialogs/GotoDialog.h
  dialogs/PrintTab.h
  dialogs/SettingsDialog.h
  dialogs/SettingsDialogResource.h
  jobs/PrintConfiguration.h
  jobs/PrintElements.h
  jobs/WinTestPage.h
  jobs/PrintJob.h
  rendering/ContentRenderer.h
  rendering/DisplayStyle.h
  rendering/FormattedDataWide.h
  rendering/LineCache.h
  rendering/SelectionController.h
  rendering/SelectionState.h
  rendering/VirtualScrollView.h
)

# Find WIL (Windows Implementation Libraries)
find_package(wil CONFIG REQUIRED)

find_package(spdlog CONFIG REQUIRED)

# Create Windows GUI executable (WIN32 flag suppresses console window)
#
# windows/fview.manifest (FVIEW_WINDOWS_MANIFEST, root CMakeLists.txt) is shared by every
# Windows executable.
# Listed as a source, MSVC's linker merges it with the manifest it generates itself -- the
# UAC requestedExecutionLevel -- and embeds the result, relinking only when the file
# changes. It declares Common Controls v6, the supported OS, per-monitor-v2 DPI awareness
# and the UTF-8 process code page.
add_executable(fview WIN32 ${GUI_SOURCES} ${GUI_HEADERS} ${FVIEW_WINDOWS_MANIFEST})

# guiwin32/ root is the include base: subdirectory files reference root headers
# ("resource.h") and sibling trees ("rendering/LineCache.h") through this path
target_include_directories(fview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${FVIEW_GENERATED_DIR})

# Link to backend library (all business logic)
target_link_libraries(fview PRIVATE fview_backend)

# Link WIL (header-only library with RAII helpers)
target_link_libraries(fview PRIVATE WIL::WIL)

# Link with spdlog library
target_link_libraries(fview PRIVATE spdlog::spdlog)

# Link Windows-specific libraries
target_link_libraries(fview PRIVATE
  d2d1      # Direct2D
  dwrite    # DirectWrite
  user32    # Window management
  gdi32     # GDI (for compatibility)
  comctl32  # Common Controls (for ListView subclassing)
  comdlg32  # Common Dialogs (PrintDlgEx, PageSetupDlg, GetSaveFileName)
  shell32   # CommandLineToArgvW, SHGetKnownFolderPath
  advapi32  # Registry APIs
  winspool  # OpenPrinter, DocumentProperties, DeviceCapabilities (PageAttributes)
)

# C++20 standard
target_compile_features(fview PRIVATE cxx_std_20)

# Output to _bin/guiwin32/
set_target_properties(fview PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/guiwin32
  RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR}/guiwin32/Debug
  RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/guiwin32/Release
)

# Enable Unicode.
# Windows 10 (0x0A00): the manifest declares Windows 10/11 as the supported OS, and the
# high-DPI work needs GetDpiForWindow (Windows 10 1607), which older targets do not declare.
target_compile_definitions(fview PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00)

# Warning level
if(MSVC)
  target_compile_options(fview PRIVATE /W4 /utf-8)
else()
  target_compile_options(fview PRIVATE -Wall -Wextra -pedantic)
endif()
