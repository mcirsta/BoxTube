# BoxTube desktop (Qt 6 Quick + libmpv over the core). Windows x64 for now.
cmake_minimum_required(VERSION 3.21)
project(boxtube_desktop VERSION 0.1.0 LANGUAGES CXX)   # the version the installer carries (scripts/package-windows.ps1)
if(WIN32)
  enable_language(RC)   # boxtube.rc: the program icon
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
get_filename_component(BT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 OpenGL)
qt_standard_project_setup(REQUIRES 6.5)

add_subdirectory(${BT_ROOT}/core ${CMAKE_BINARY_DIR}/core)

qt_add_executable(boxtube WIN32
  src/main.cpp src/mpvitem.cpp src/mpvitem.h src/formats.cpp src/formats.h src/abr.cpp src/abr.h src/videorenderer.cpp src/videorenderer.h src/videolist.cpp src/videolist.h src/account.cpp src/account.h src/downloads.cpp src/downloads.h src/sponsorblock.cpp src/sponsorblock.h src/windowframe.cpp src/windowframe.h)
if(WIN32)
  target_sources(boxtube PRIVATE boxtube.rc)
endif()
# The icon at every size (app/icons, made by scripts/make-icons.mjs): window and taskbar icon, the header's logo.
set(BT_ICON_SIZES 16 20 24 32 40 48 64 128 256 512)
list(TRANSFORM BT_ICON_SIZES REPLACE "(.+)" "${BT_ROOT}/app/icons/png/boxtube-\\1.png" OUTPUT_VARIABLE BT_ICON_PNGS)
qt_add_resources(boxtube "icons" PREFIX "/icons" BASE "${BT_ROOT}/app/icons/png" FILES ${BT_ICON_PNGS})
qt_add_resources(boxtube "ui" PREFIX "/ui" BASE "${BT_ROOT}/app/icons/ui" FILES ${BT_ROOT}/app/icons/ui/back-light.svg ${BT_ROOT}/app/icons/ui/back-dark.svg)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(boxtube URI BoxTube VERSION 1.0 QML_FILES qml/Main.qml qml/Theme.qml qml/RoundedImage.qml qml/Thumbnail.qml
  qml/SearchBar.qml qml/VideoCard.qml qml/SearchRow.qml qml/RelatedRow.qml qml/WatchView.qml qml/ChannelView.qml
  qml/Sections.qml qml/ShortCard.qml qml/PlaylistCard.qml qml/CommentBody.qml qml/CommentRow.qml qml/PlaylistView.qml qml/ShortsView.qml qml/AccountButton.qml qml/PlayerSettings.qml qml/WheelScroll.qml
  qml/Glyph.qml qml/MenuEntry.qml qml/ThemeChoices.qml qml/Sidebar.qml qml/ShareMenu.qml qml/DownloadMenu.qml qml/DownloadChoices.qml qml/ListDownloadMenu.qml qml/StreamingChoices.qml qml/AudioOnlyChoice.qml qml/SponsorBlockEntry.qml qml/SponsorBlockPage.qml qml/AppearanceEntry.qml qml/AppearancePage.qml qml/BrowserTab.qml qml/TabStrip.qml qml/NewTabOpener.qml)

target_include_directories(boxtube PRIVATE src ${BT_ROOT}/third_party/mpv-0.42.0/include)
target_link_libraries(boxtube PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL boxtube_core
  ${BT_ROOT}/build/third_party/mpv-x64-build/mpv-2.lib d3d11 dxgi ole32)

# Linux: the menu entry and the icon in the hicolor theme
if(UNIX AND NOT APPLE)
  install(TARGETS boxtube RUNTIME DESTINATION bin)
  install(FILES ${BT_ROOT}/app/icons/boxtube.desktop DESTINATION share/applications)
  install(FILES ${BT_ROOT}/app/icons/boxtube.svg DESTINATION share/icons/hicolor/scalable/apps)
  foreach(size 16 24 32 48 64 128 256 512)
    install(FILES ${BT_ROOT}/app/icons/png/boxtube-${size}.png DESTINATION share/icons/hicolor/${size}x${size}/apps RENAME boxtube.png)
  endforeach()
endif()
