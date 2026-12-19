# qmake project for the shared Qt window (the CMake build in the top folder does the same).
#   cd app && qmake atc_gui.pro && make        ->  app/atc_gui
# Run it from the top folder:  ./app/atc_gui   (it looks for ./module1-242809, ./m2_gates ...)
QT += widgets
CONFIG += c++14
TARGET = atc_gui
TEMPLATE = app
INCLUDEPATH += . ../gui
SOURCES += main.cpp
HEADERS += radar_model.h radar_widgets.h radartab.h ../gui/gatestab.h ../gui/inspecttab.h
