TEMPLATE = app
TARGET = archivar-test
CONFIG += console c++11
QT = core network concurrent
LIBS += -larchive -lutil
SOURCES += main.cpp ../src/archiveio.cpp ../src/backend.cpp ../src/fileops.cpp ../src/recentfiles.cpp ../src/rootmode.cpp
HEADERS += ../src/archiveio.h ../src/backend.h ../src/fileops.h ../src/recentfiles.h ../src/rootmode.h
