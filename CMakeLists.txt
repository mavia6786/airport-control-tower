cmake_minimum_required(VERSION 3.10)
project(airport_tower)
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_AUTOMOC ON)
find_package(Qt5 REQUIRED COMPONENTS Widgets)

add_executable(atc_gui
    gui/main.cpp
    gui/runwaytab.h
    gui/gatestab.h
    gui/weathertab.h)
target_link_libraries(atc_gui Qt5::Widgets)
