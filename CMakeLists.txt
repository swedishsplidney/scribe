cmake_minimum_required(VERSION 3.25)
project(scribe VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL3 REQUIRED CONFIG)
find_package(glm  REQUIRED CONFIG)

add_library(scribe STATIC
    src/font_loader.cpp
    src/ui_color_picker.cpp
    src/ui_dropdown.cpp
    src/ui_element.cpp
    src/ui_input_box.cpp
    src/ui_manager.cpp
    src/ui_menu_bar.cpp
    src/ui_scrollable_container.cpp
    external/stb/stb_truetype.cpp)
add_library(scribe::scribe ALIAS scribe)

target_include_directories(scribe PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/external/stb>)
target_link_libraries(scribe PUBLIC glm::glm SDL3::SDL3)
