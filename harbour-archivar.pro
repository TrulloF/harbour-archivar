TARGET = harbour-archivar

CONFIG += sailfishapp c++11
QT += quick concurrent

QMAKE_LFLAGS += -rdynamic

# from the spec, for the about page
isEmpty(APP_VERSION): APP_VERSION = dev
DEFINES += APP_VERSION=\\\"$$APP_VERSION\\\"

# libarchive from the system (zip, 7z, tar, rar, iso …); plain LIBS, PKGCONFIG
# would disturb sailfishapp
LIBS += -larchive -lutil

SOURCES += src/harbour-archivar.cpp \
    src/archiveio.cpp \
    src/archivesession.cpp \
    src/archiveimageprovider.cpp \
    src/dirmodel.cpp \
    src/backend.cpp \
    src/fileops.cpp \
    src/recentfiles.cpp \
    src/rootmode.cpp

HEADERS += src/archiveio.h \
    src/archivesession.h \
    src/archiveimageprovider.h \
    src/dirmodel.h \
    src/backend.h \
    src/fileops.h \
    src/recentfiles.h \
    src/rootmode.h \
    src/locale.h

DISTFILES += qml/harbour-archivar.qml \
    qml/cover/CoverPage.qml \
    qml/pages/*.qml \
    rpm/harbour-archivar.spec \
    harbour-archivar.desktop

SAILFISHAPP_ICONS = 86x86 108x108 128x128 172x172
