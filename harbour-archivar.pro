TARGET = harbour-archivar

CONFIG += sailfishapp c++11
QT += quick concurrent

QMAKE_LFLAGS += -rdynamic

# The version lives only in the spec (Version:). qmake runs in the build
# engine, so it can read the spec from the source tree (shown on the About page).
APP_VERSION = $$system("grep -m1 '^Version:' $$_PRO_FILE_PWD_/rpm/harbour-archivar.spec | tr -s ' ' | cut -d' ' -f2 | tr -cd '[:alnum:].'")
isEmpty(APP_VERSION): error("Could not read Version: from rpm/harbour-archivar.spec")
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
    src/locale.h \
    src/translation.h

DISTFILES += qml/harbour-archivar.qml \
    qml/cover/CoverPage.qml \
    qml/pages/*.qml \
    qml/components/*.qml \
    rpm/harbour-archivar.spec \
    harbour-archivar.desktop \
    translations/*.ts

# The texts in the code are German; -de stays untranslated, -en is the
# translation for every other language (src/translation.h).
TRANSLATIONS += translations/harbour-archivar-de.ts \
    translations/harbour-archivar-en.ts

SAILFISHAPP_ICONS = 86x86 108x108 128x128 172x172
