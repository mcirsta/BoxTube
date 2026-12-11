# BoxTube desktop (Qt 6 Quick + libmpv over the core). Windows x64 for now.
cmake_minimum_required(VERSION 3.21)
project(boxtube_desktop LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
get_filename_component(BT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 OpenGL)
qt_standard_project_setup(REQUIRES 6.5)

add_subdirectory(${BT_ROOT}/core ${CMAKE_BINARY_DIR}/core)

qt_add_executable(boxtube WIN32
  src/main.cpp src/mpvitem.cpp src/mpvitem.h src/formats.cpp src/formats.h src/videorenderer.cpp src/videorenderer.h src/videolist.cpp src/videolist.h)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(boxtube URI BoxTube VERSION 1.0 QML_FILES qml/Main.qml qml/Theme.qml qml/RoundedImage.qml qml/Thumbnail.qml
  qml/SearchBar.qml qml/VideoCard.qml qml/SearchRow.qml qml/RelatedRow.qml qml/WatchView.qml qml/ChannelView.qml
  qml/Sections.qml qml/ShortCard.qml qml/PlaylistCard.qml qml/CommentBody.qml qml/CommentRow.qml qml/PlaylistView.qml qml/ShortsView.qml)

target_include_directories(boxtube PRIVATE src ${BT_ROOT}/third_party/mpv-0.42.0/include)
target_link_libraries(boxtube PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL boxtube_core
  ${BT_ROOT}/build/third_party/mpv-x64-build/mpv-2.lib d3d11 dxgi)
