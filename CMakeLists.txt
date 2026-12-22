cmake_minimum_required(VERSION 3.22)
project(CaelestiaWin VERSION 0.7.2 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(Qt6 6.8 REQUIRED COMPONENTS Quick Svg Network Concurrent)
qt_standard_project_setup(REQUIRES 6.8)
add_executable(CaelestiaOnly WIN32 src/NoTaskbar.cpp)
target_link_libraries(CaelestiaOnly PRIVATE user32 shell32)
set_property(TARGET CaelestiaOnly PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
qt_add_executable(CaelestiaWin WIN32 src/main.cpp src/Radios.h src/Radios.cpp src/Desktop.cpp src/Desktop.h src/Services.h src/MediaTimeline.h src/Services.cpp src/WorkspaceTransition.h src/WorkspaceTransition.cpp src/Media.cpp
    src/Telemetry.cpp src/Telemetry.h src/Spectrum.cpp src/Spectrum.h src/Capture.cpp src/Capture.h
    src/Taskbar.cpp src/Taskbar.h src/Tray.cpp src/Tray.h src/Inbox.cpp src/Inbox.h src/Tiling.cpp src/Tiling.h src/WinKeys.cpp src/WinKeys.h src/AppPaths.h
    vendor/material/cpp/utils/utils.cc vendor/material/cpp/cam/cam.cc
    vendor/material/cpp/cam/hct.cc vendor/material/cpp/cam/hct_solver.cc
    vendor/material/cpp/cam/viewing_conditions.cc)
target_include_directories(CaelestiaWin PRIVATE vendor/material)
# QML is embedded as resources. windeployqt scans only qml/ at deployment.
set_property(TARGET CaelestiaWin PROPERTY QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
target_compile_definitions(CaelestiaWin PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(CaelestiaWin PRIVATE /utf-8 /W4)
target_link_libraries(CaelestiaWin PRIVATE Qt6::Quick Qt6::Svg Qt6::Network Qt6::Concurrent windowsapp oleaut32 gdi32 comdlg32 advapi32 shell32 user32 ole32 dwmapi iphlpapi dxgi pdh dxva2 wbemuuid wlanapi bthprops setupapi)
qt_add_resources(CaelestiaWin fonts PREFIX "/" FILES
    assets/Sans.ttf assets/MaterialSymbolsRounded.ttf assets/logo.svg)
qt_add_resources(CaelestiaWin ui PREFIX "/" FILES
    qml/Nexus.qml qml/Wireless.qml qml/Motion.qml qml/UsageRing.qml qml/Record.qml qml/Companion.qml qml/Workspaces.qml qml/Utilities.qml qml/AudioPanel.qml qml/DesktopClock.qml qml/CaptureOverlay.qml qml/LockScreen.qml
    qml/Main.qml qml/Dashboard.qml qml/Launcher.qml qml/Action.qml qml/Label.qml qml/Icon.qml qml/Hub.qml qml/Edges.qml qml/Controls.qml qml/Session.qml qml/Dock.qml qml/Notifications.qml qml/TrayPanel.qml qml/WindowsPanel.qml)
