#ifdef QT_QML_DEBUG
#include <QtQuick>
#endif

#include <sailfishapp.h>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickView>
#include <QUrl>
#include <QDir>
#include <QFileInfo>
#include <QtQml>

#include <clocale>
#include <cstring>
#include <langinfo.h>
#include <sys/stat.h>

#include "archiveimageprovider.h"
#include "archivesession.h"
#include "dirmodel.h"
#include "rootmode.h"
#include "translation.h"
#include "locale.h"

#include <archive.h>
#include <cstdlib>

static ArchiveSession* s_session = nullptr;

static QObject* sessionProvider(QQmlEngine*, QJSEngine*)
{
    QQmlEngine::setObjectOwnership(s_session, QQmlEngine::CppOwnership);
    return s_session;
}

// One-time move into our common folder layout (github/CLAUDE.md, "Folders"):
// ~/.config, ~/.local/share and ~/.cache/io.github.trullof/<app>. Only while
// the new place is still free, so a newer state is never overwritten.
static bool moveOnce(const QString& from, const QString& to)
{
    if (!QFileInfo::exists(from) || QFileInfo::exists(to))
        return false;
    QDir().mkpath(QFileInfo(to).absolutePath());
    if (!QDir().rename(from, to)) {
        qWarning("Could not move %s to %s", qPrintable(from), qPrintable(to));
        return false;
    }
    return true;
}

// up to 0.3.10: ~/.local/share/harbour-archivar/archivar.ini and ~/.cache/harbour-archivar
static void migrateFolders()
{
    const QString home = QDir::homePath();
    moveOnce(home + QStringLiteral("/.local/share/harbour-archivar/archivar.ini"), ArchiveSession::settingsFile());
    QDir().rmdir(home + QStringLiteral("/.local/share/harbour-archivar"));
    QDir(home + QStringLiteral("/.cache/harbour-archivar")).removeRecursively(); // previews only
}

Q_DECL_EXPORT int main(int argc, char* argv[])
{
    // the launcher hands out umask 0; extracted files get normal permissions
    umask(022);
    // libarchive converts file names through the locale: make it UTF-8
    ensureUtf8Locale();

    // root helper, started by the app through devel-su: no window, talks
    // only over the inherited socket (fd 3)
    // argv[3]: the app's language, so the helper's messages match it
    if ((argc == 3 || argc == 4) && qstrcmp(argv[1], "--root-helper") == 0)
        return runRootHelper(atoi(argv[2]), argc == 4 ? QString::fromLatin1(argv[3]) : QString());

    QScopedPointer<QGuiApplication> app(SailfishApp::application(argc, argv));
    app->setOrganizationName(QStringLiteral("io.github.trullof"));
    app->setApplicationName(QStringLiteral("harbour-archivar"));
    installTranslation(app.data());
    migrateFolders();

    // an archive given on the command line (opened from a file manager)
    QString startFile;
    const QStringList args = app->arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString a = args.at(i);
        if (a.startsWith(QLatin1Char('-')))
            continue;
        startFile = a.startsWith(QLatin1String("file://")) ? QUrl(a).toLocalFile() : a;
        break;
    }

    ArchiveSession session;
    s_session = &session;
    qmlRegisterSingletonType<ArchiveSession>("Archivar", 1, 0, "Archive", sessionProvider);
    qmlRegisterType<DirModel>("Archivar", 1, 0, "DirModel");

    QScopedPointer<QQuickView> view(SailfishApp::createView());
    view->engine()->addImageProvider(QStringLiteral("archivar"), new ArchiveImageProvider(&session));
    view->rootContext()->setContextProperty(QStringLiteral("startFile"), startFile);
    view->rootContext()->setContextProperty(QStringLiteral("appVersion"), QStringLiteral(APP_VERSION));
    view->rootContext()->setContextProperty(QStringLiteral("libarchiveVersion"), QString::fromLatin1(archive_version_string()));
    view->setSource(SailfishApp::pathToMainQml());
    view->show();
    return app->exec();
}
