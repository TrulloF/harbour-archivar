TEMPLATE = app
TARGET = archivar-test
CONFIG += console c++11
QT = core
LIBS += -larchive
SOURCES += main.cpp ../src/archiveio.cpp
HEADERS += ../src/archiveio.h
