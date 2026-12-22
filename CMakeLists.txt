cmake_minimum_required(VERSION 3.10)
project(airport_tower C CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt5 REQUIRED COMPONENTS Widgets)

# One shared Qt window: tab 1 = M1 (app/), tabs 2 and 3 = the M2 / M3 widgets in gui/
add_executable(atc_gui
    app/main.cpp
    app/radar_model.h
    app/radar_widgets.h
    app/radartab.h
    gui/gatestab.h
    gui/inspecttab.h)
target_include_directories(atc_gui PRIVATE app gui)
target_link_libraries(atc_gui Qt5::Widgets)

# the C programs of Module 1 (radar_engine, legtrack ...) are built with their own Makefile
add_custom_target(module1 ALL
    COMMAND make -C ${CMAKE_SOURCE_DIR}/module1-242809
    COMMENT "Building Module 1 (radar_engine, legtrack, experiments)")
add_dependencies(atc_gui module1)
