# BoxTube desktop (Qt 6 Quick over the core; plays with libmpv, on macOS with app/native-mac). Windows x64 and macOS.
cmake_minimum_required(VERSION 3.21)
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 14.4 CACHE STRING "Qt 6.12's minimum")
endif()
option(BOXTUBE_NATIVE_PLAYER "Windows: our own player (app/native-win) instead of mpv" OFF)
project(boxtube_desktop VERSION 0.1.0 LANGUAGES CXX)   # the version the installer carries (scripts/package-windows.ps1)
if(WIN32)
  enable_language(RC)   # boxtube.rc: the program icon
endif()
if(APPLE)
  enable_language(C OBJCXX)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
get_filename_component(BT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2)
qt_standard_project_setup(REQUIRES 6.5)

add_subdirectory(${BT_ROOT}/core ${CMAKE_BINARY_DIR}/core)

qt_add_executable(boxtube WIN32
  src/main.cpp src/playeritem.cpp src/playeritem.h src/playing.h src/formats.cpp src/formats.h src/abr.cpp src/abr.h src/videolist.cpp src/videolist.h src/account.cpp src/account.h src/downloads.cpp src/downloads.h src/sponsorblock.cpp src/sponsorblock.h src/windowframe.cpp src/windowframe.h)
if(WIN32)
  target_sources(boxtube PRIVATE boxtube.rc src/diagnostics_win.cpp src/diagnostics.h)
  target_compile_definitions(boxtube PRIVATE BOXTUBE_VERSION="${PROJECT_VERSION}")
  # boxtube.pdb, for the names in a crash's stack (diagnostics_win.cpp); the program names it without its folder
  target_compile_options(boxtube PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/Z7>)
  target_link_options(boxtube PRIVATE /DEBUG /OPT:REF /OPT:ICF /PDBALTPATH:%_PDB%)
endif()
if(APPLE)
  # app/native-mac: the player on macOS's own parts
  set(BT_NATIVE ${BT_ROOT}/app/native-mac)
  set(BT_DAV1D ${BT_ROOT}/third_party/dav1d-1.5.5/include)
  set(BT_NATIVE_SOURCES ${BT_NATIVE}/nativeplayer.mm ${BT_NATIVE}/nativesurface.mm ${BT_NATIVE}/videodecoder.mm ${BT_NATIVE}/decoderfreeze.mm)
  target_sources(boxtube PRIVATE src/macos.mm src/macos.h src/diagnostics.mm src/diagnostics.h src/playeritem_mac.cpp ${BT_NATIVE_SOURCES} ${BT_NATIVE}/vp9feed.cpp)
  set_source_files_properties(${BT_NATIVE_SOURCES} PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  target_include_directories(boxtube PRIVATE ${BT_NATIVE} ${BT_ROOT}/build/third_party${BT_MAC_SUFFIX}/ffmpeg-dl ${BT_ROOT}/third_party/ffmpeg ${BT_DAV1D})
  set_target_properties(boxtube PROPERTIES MACOSX_BUNDLE TRUE OUTPUT_NAME BoxTube MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in
    BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "@executable_path/../Frameworks")
elseif(WIN32 AND BOXTUBE_NATIVE_PLAYER)
  # app/native-win: the player on Windows' own parts, which is to take mpv's place
  find_package(Qt6 6.5 REQUIRED COMPONENTS QuickPrivate GuiPrivate)
  set(BT_NATIVE ${BT_ROOT}/app/native-win)
  set(BT_PLAYER ${BT_ROOT}/app/player)
  set(BT_DAV1D ${BT_ROOT}/third_party/mpv-0.42.0/subprojects/dav1d-1.5.5/include ${BT_ROOT}/build/third_party/dav1d-x64/include)
  target_sources(boxtube PRIVATE src/playeritem_win.cpp src/mediasource.h ${BT_NATIVE}/nativeplayer.cpp ${BT_NATIVE}/nativesurface.cpp ${BT_NATIVE}/d3d11video.cpp ${BT_NATIVE}/sound.cpp ${BT_PLAYER}/log.cpp ${BT_PLAYER}/tempo.cpp ${BT_PLAYER}/videodecoder.cpp)
  target_include_directories(boxtube PRIVATE ${BT_NATIVE} ${BT_ROOT}/build/third_party/ffmpeg-dl-x64 ${BT_ROOT}/third_party/mpv-0.42.0/subprojects/ffmpeg ${BT_DAV1D})
  target_compile_definitions(boxtube PRIVATE BOXTUBE_NATIVE_PLAYER NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
  find_package(Qt6 6.5 REQUIRED COMPONENTS OpenGL)
  target_sources(boxtube PRIVATE src/playeritem_mpv.cpp src/videorenderer.cpp src/videorenderer.h)
  target_include_directories(boxtube PRIVATE ${BT_ROOT}/third_party/mpv-0.42.0/include)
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
  qml/Glyph.qml qml/MenuEntry.qml qml/ThemeChoices.qml qml/Sidebar.qml qml/ShareMenu.qml qml/DownloadMenu.qml qml/DownloadChoices.qml qml/ListDownloadMenu.qml qml/StreamingChoices.qml qml/AudioOnlyChoice.qml qml/SaveLogs.qml qml/SponsorBlockEntry.qml qml/SponsorBlockPage.qml qml/AppearanceEntry.qml qml/AppearancePage.qml qml/BrowserTab.qml qml/TabStrip.qml qml/NewTabOpener.qml)

target_include_directories(boxtube PRIVATE src)
target_link_libraries(boxtube PRIVATE Qt6::Quick Qt6::QuickControls2 boxtube_core)
if(APPLE)
  target_link_libraries(boxtube PRIVATE ${BT_ROOT}/build/third_party${BT_MAC_SUFFIX}/dav1d/src/libdav1d.a
    "-framework AppKit" "-framework AVFoundation" "-framework QuartzCore" "-framework CoreVideo" "-framework VideoToolbox" "-framework CoreMedia" "-framework IOKit")
elseif(WIN32 AND BOXTUBE_NATIVE_PLAYER)
  target_link_libraries(boxtube PRIVATE Qt6::QuickPrivate Qt6::GuiPrivate ${BT_ROOT}/build/third_party/dav1d-x64/src/libdav1d.a d3d11 dxgi dxguid dcomp d3dcompiler dwmapi avrt ole32)
else()
  target_link_libraries(boxtube PRIVATE Qt6::OpenGL ${BT_ROOT}/build/third_party/mpv-x64-build/mpv-2.lib d3d11 dxgi ole32)
endif()

# Linux: the menu entry and the icon in the hicolor theme
if(UNIX AND NOT APPLE)
  install(TARGETS boxtube RUNTIME DESTINATION bin)
  install(FILES ${BT_ROOT}/app/icons/boxtube.desktop DESTINATION share/applications)
  install(FILES ${BT_ROOT}/app/icons/boxtube.svg DESTINATION share/icons/hicolor/scalable/apps)
  foreach(size 16 24 32 48 64 128 256 512)
    install(FILES ${BT_ROOT}/app/icons/png/boxtube-${size}.png DESTINATION share/icons/hicolor/${size}x${size}/apps RENAME boxtube.png)
  endforeach()
endif()
