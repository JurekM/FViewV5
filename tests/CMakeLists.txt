# Test Executable - GTest-based unit tests

# Test source files
set(TEST_SOURCES
    AppPathsTests.cpp
    BackgroundJobTests.cpp
    BookmarkStoreTests.cpp
    ChunkWindowWalkTests.cpp
    ContentSearchControllerTests.cpp
    DataProviderTests.cpp
    DiskChunkReaderTests.cpp
    ExportJobTests.cpp
    FormattedDataTests.cpp
    FormattedDataTypedTests.cpp
    HexDumpFormatterTests.cpp
    HttpChunkReaderTests.cpp
    LineCacheTypedTests.cpp
    ManagerTests.cpp
    NonAsciiPathTests.cpp
    PlainTextFormatterTests.cpp
    PlatformFontTests.cpp
    PrintHeaderTextTests.cpp
    PrintLayoutTests.cpp
    PrintStyleTests.cpp
    PrintTestPageTests.cpp
    ProgressThrottleTests.cpp
    ReadErrorTests.cpp
    RecentFilesTests.cpp
    ScrollModelTests.cpp
    SearchEngineTests.cpp
    SelectionControllerTests.cpp
    SelectionTextTests.cpp
    SessionLogTests.cpp
    StatusBarTextTests.cpp
    ExportRangeTests.cpp
    SizeParseTests.cpp
    CommandLineTests.cpp
    ColorSchemesTests.cpp
    SettingsManagerTests.cpp
    SettingsTests.cpp
    StringsFormatterTests.cpp
    StyleCheckTests.cpp
    StyleColorTests.cpp
    StyleComposerTests.cpp
    StyleModelTests.cpp
    StyleSampleTests.cpp
    TestMain.cpp
    TextConvertTests.cpp
    UtilitiesTests.cpp
)

# GUI test source files (Windows only)
if(WIN32 AND BUILD_GUI_WIN32)
    list(APPEND TEST_SOURCES
        CmdArgsTests.cpp
        DisplayStyleTests.cpp
        DpiScaleTests.cpp
        FontResolveTests.cpp
        FormattedDataWideTests.cpp
        LineCacheTests.cpp
        PageAttributesTests.cpp
    )
endif()

# guiwin32/ sources that are platform-independent and tested on all platforms
# (they include only common/ headers and the portable gui shims). Note: the
# find/wrap/status policy itself now lives in fview::ContentSearchControllerT
# (common/, linked via fview_backend) and needs no separate listing here —
# ContentSearchController.cpp only contributes makeHighlights(), which stays
# platform-specific but is still Win32-free so it runs on Linux CI too.
# ExportJob.cpp is not here: it lives in common/ and arrives via fview_backend.
set(GUI_PORTABLE_TEST_SOURCES
    ../guiwin32/ContentSearchController.cpp
)

# GUI sources needed for testing (Windows only)
if(WIN32 AND BUILD_GUI_WIN32)
    set(GUI_TEST_SOURCES
        ../guiwin32/rendering/FormattedDataWide.cpp
        ../guiwin32/Helpers.cpp
        ../guiwin32/FontResolve.cpp
        ../guiwin32/PageAttributes.cpp
        ../guiwin32/rendering/DisplayStyle.cpp
    )
else()
    set(GUI_TEST_SOURCES)
endif()

# Create test executable
add_executable(fviewTests ${TEST_SOURCES}
               ${GUI_PORTABLE_TEST_SOURCES} ${GUI_TEST_SOURCES}
               ${FVIEW_WINDOWS_MANIFEST})

# Include directories (guiwin32/ root is needed by the portable gui sources/shims)
target_include_directories(fviewTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
                           ${CMAKE_SOURCE_DIR}/guiwin32)

# Link to backend library
target_link_libraries(fviewTests PRIVATE fview_backend)

# GUI libraries (Windows only - needed for DisplayStyle and ExportJob tests)
if(WIN32 AND BUILD_GUI_WIN32)
    target_link_libraries(fviewTests PRIVATE
        d2d1      # Direct2D
        dwrite    # DirectWrite
        user32    # PostMessage (used by ExportJob worker thread)
        winspool  # PageAttributes reaches the printer; its decisions are what is tested
    )
    find_package(wil CONFIG REQUIRED)
    target_link_libraries(fviewTests PRIVATE WIL::WIL)
    find_package(spdlog CONFIG REQUIRED)
    target_link_libraries(fviewTests PRIVATE spdlog::spdlog)
endif()

# We need Google test for this build
enable_testing()
find_package(GTest CONFIG REQUIRED)
target_link_libraries(fviewTests PRIVATE GTest::gtest GTest::gtest_main)
add_test(AllTestsInMain fviewTests)

# Warning level
if(MSVC)
  target_compile_options(fviewTests PRIVATE /W4 /utf-8)
else()
  target_compile_options(fviewTests PRIVATE -Wall -Wextra -pedantic)
endif()
