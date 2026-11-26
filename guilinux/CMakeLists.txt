find_package(Qt6 REQUIRED COMPONENTS Widgets PrintSupport)
find_package(spdlog CONFIG REQUIRED)

set(QT_GUI_SOURCES
    main.cpp
    MainWindow.h
    MainWindow.cpp
    QtPrintEngine.h
    QtPrintEngine.cpp
    QtPrintJob.h
    QtPrintJob.cpp
    QtTestPage.h
    QtTestPage.cpp
    QtNotifier.h
    ContentView.h
    ContentView.cpp
    LineRenderer.h
    LineRenderer.cpp
    DisplayStyleQt.h
    DisplayStyleQt.cpp
    AboutDialog.h
    AboutDialog.cpp
    ExportDialog.h
    ExportDialog.cpp
    GotoDialog.h
    GotoDialog.cpp
    SearchController.h
    SearchController.cpp
    FindBar.h
    FindBar.cpp
    FontResolve.h
    FontResolve.cpp
    FontChooser.h
    FontChooser.cpp
    ColorPatch.h
    ShellIntegration.h
    ShellIntegration.cpp
    SettingsDialog.h
    SettingsDialog.cpp
    PrintTab.h
    PrintTab.cpp
    PrintPreview.h
    PrintPreview.cpp
    DisplayPreview.h
    DisplayPreview.cpp
)

add_executable(fview ${QT_GUI_SOURCES})

set_target_properties(fview PROPERTIES AUTOMOC ON)

target_link_libraries(fview PRIVATE fview_backend Qt6::Widgets Qt6::PrintSupport spdlog::spdlog)

target_compile_features(fview PRIVATE cxx_std_20)

target_include_directories(fview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
