# Backend Library - Shared by CLI, GUI, and Tests
# This library contains all business logic and is platform-agnostic (C++20 only)

# Backend source files
set(BACKEND_SOURCES
    AppPaths.cpp
    Bookmarks.cpp
    BookmarkStore.cpp
    ContentSearchControllerT.cpp
    DataProviderT.cpp
    DiskChunkReader.cpp
    ExportJob.cpp
    FileInfo.cpp
    HexDumpFormatter.cpp
    HttpChunkReader.cpp
    LineCache.cpp
    Manager.cpp
    PlainTextFormatter.cpp
    PlatformFont.cpp
    PrintHeaderText.cpp
    PrintLayout.cpp
    PrintStyle.cpp
    PrintTestPage.cpp
    RecentFiles.cpp
    ScrollModel.cpp
    SearchEngine.cpp
    SearchWorker.cpp
    SelectionController.cpp
    SessionLog.cpp
    StatusBarText.cpp
    ExportRange.cpp
    MemoryChunkReader.cpp
    SizeParse.cpp
    ColorSchemes.cpp
    CommandLine.cpp
    Settings.cpp
    SettingsDefaults.cpp
    SettingsManager.cpp
    StringsFormatter.cpp
    StyleColor.cpp
    StyleCheck.cpp
    StyleComposer.cpp
    StyleModel.cpp
    StyleSample.cpp
)

# Backend header files
set(BACKEND_HEADERS
    AppPaths.h
    BackgroundJob.h
    Bookmarks.h
    BookmarkStore.h
    BuildInfo.h
    Chunk.h
    ChunkWindowWalk.h
    ColorSchemes.h
    ContentSearchControllerT.h
    DataProviderT.h
    ChunkReader.h
    DiskChunkReader.h
    ExportJob.h
    FileInfo.h
    FormattedData.h
    Formatter.h
    FormatterOptionsImpl.h
    HexDumpFormatter.h
    HttpChunkReader.h
    LineCache.h
    Manager.h
    OutputDiagnostic.h
    PlainTextFormatter.h
    PlatformFont.h
    PrintHeaderText.h
    PrintLayout.h
    PrintStyle.h
    PrintTestPage.h
    ProcessingRequest.h
    ProgressThrottle.h
    SessionLog.h
    StatusBarText.h
    ExportRange.h
    MemoryChunkReader.h
    SizeParse.h
    CommandLine.h
    ReadDirection.h
    ReadErrorTally.h
    RecentFiles.h
    ScrollModel.h
    SearchEngine.h
    SearchWorker.h
    SelectionController.h
    SelectionState.h
    Settings.h
    SettingsManager.h
    StdBookmarkStore.h
    StringsFormatter.h
    StyleColor.h
    StyleCheck.h
    StyleComposer.h
    StyleModel.h
    StyleSample.h
    Utilities.h
    WorkerNotifier.h
)

# Build stamp: fview_buildinfo has no output-dependency check, so it runs on
# EVERY build and rewrites BuildInfo.cpp (the dev build number increments each
# time — see cmake/MakeBuildInfo.cmake). The one-file recompile + relink per
# build is the accepted cost of an always-current stamp.
set(BUILDINFO_CPP ${CMAKE_CURRENT_BINARY_DIR}/BuildInfo.cpp)
add_custom_target(fview_buildinfo
    COMMAND ${CMAKE_COMMAND}
            -DOUT=${BUILDINFO_CPP}
            -DVERSION=${PROJECT_VERSION}
            -DCOUNTER=${CMAKE_SOURCE_DIR}/.fview-buildnum
            -DSRC=${CMAKE_SOURCE_DIR}
            -DOFFICIAL=${FVIEW_OFFICIAL_BUILD}
            -P ${CMAKE_SOURCE_DIR}/cmake/MakeBuildInfo.cmake
    BYPRODUCTS ${BUILDINFO_CPP}
    COMMENT "Stamping BuildInfo.cpp")
set_source_files_properties(${BUILDINFO_CPP} PROPERTIES GENERATED TRUE)

# Create backend library (static)
add_library(fview_backend STATIC ${BACKEND_SOURCES} ${BACKEND_HEADERS} ${BUILDINFO_CPP})
add_dependencies(fview_backend fview_buildinfo)

# Find and link libcurl
find_package(CURL REQUIRED QUIET)
target_link_libraries(fview_backend PUBLIC CURL::libcurl)

find_package(spdlog CONFIG REQUIRED)
target_link_libraries(fview_backend PUBLIC spdlog::spdlog)

find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(fview_backend PUBLIC nlohmann_json::nlohmann_json)

# Enable CURL support
target_compile_definitions(fview_backend PUBLIC CURL_AVAILABLE)

# Platform-specific settings
if(WIN32)
  target_compile_definitions(fview_backend PUBLIC WIN32_LEAN_AND_MEAN)
  target_compile_options(fview_backend PRIVATE /W4 /utf-8)
  # AppPaths.cpp: SHGetKnownFolderPath (shell32) + CoTaskMemFree (ole32)
  target_link_libraries(fview_backend PUBLIC shell32 ole32)
endif()

if(UNIX)
  target_link_libraries(fview_backend PUBLIC pthread)
endif()

# Include directories - make common/ headers available to all targets linking this library
target_include_directories(fview_backend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Set C++20 standard for backend
target_compile_features(fview_backend PUBLIC cxx_std_20)