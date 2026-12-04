#include "display.h"
#include "themes.h"
#include "window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QLocale>
#include <QLockFile>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTranslator>

namespace {
class ApplicationText
{
    Q_DECLARE_TR_FUNCTIONS(ApplicationText)
};

bool supportedLanguage(const QString &language)
{
    return language == QStringLiteral("fr") || language == QStringLiteral("en");
}

QString preferredLanguage(const QSettings &settings)
{
    const auto selected = settings.value(QStringLiteral("ui/language")).toString();
    if (supportedLanguage(selected))
        return selected;
    const QDir application(QCoreApplication::applicationDirPath());
    const QSettings installation(application.filePath(QStringLiteral("setup-language.ini")),
                                 QSettings::IniFormat);
    const auto installed = installation.value(QStringLiteral("language")).toString();
    if (supportedLanguage(installed))
        return installed;
    return QLocale::system().language() == QLocale::French ? QStringLiteral("fr") : QStringLiteral("en");
}

void setLanguage(const QString &language, QTranslator &dashboard, QTranslator &qtBase)
{
    qApp->removeTranslator(&dashboard);
    qApp->removeTranslator(&qtBase);
    QLocale::setDefault(QLocale(language));
    if (language != QStringLiteral("fr"))
        return;
    if (qtBase.load(QStringLiteral("qtbase_fr"), QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        qApp->installTranslator(&qtBase);
    if (dashboard.load(QStringLiteral(":/i18n/turzx_fr.qm")))
        qApp->installTranslator(&dashboard);
}

bool test(bool condition, const char *description)
{
    if (!condition)
        qCritical("Self-test failed: %s", description);
    return condition;
}

int selfTest(QApplication &app, const QString &language, const QString &expectedLanguage)
{
    if (!expectedLanguage.isEmpty() && !test(language == expectedLanguage, "selected language"))
        return 1;
    const auto french = language == QStringLiteral("fr");
    const auto themeTitle = QCoreApplication::translate("Window", "Themes");
    const auto trayAction = QCoreApplication::translate("Window", "Open dashboard");
    const auto portState = QCoreApplication::translate("TurzxDisplay", "Display unplugged");
    if (!test(themeTitle == (french ? QStringLiteral("Thèmes") : QStringLiteral("Themes"))
              && trayAction == (french ? QStringLiteral("Ouvrir le tableau de bord") : QStringLiteral("Open dashboard"))
              && portState == (french ? QStringLiteral("Écran débranché") : QStringLiteral("Display unplugged")),
              "window, tray and device translations"))
        return 1;
    QTemporaryDir storage;
    const auto path = storage.filePath(QStringLiteral("themes"));
    const auto themes = loadThemes(path);
    if (!test(storage.isValid() && themes.size() == 3, "three bundled themes"))
        return 1;
    QImage previous;
    for (const auto &theme : themes) {
        const auto landscape = renderTheme(theme, Sensors::demo(), {}, REVA_LANDSCAPE);
        const auto portrait = renderTheme(theme, Sensors::demo(), {}, REVA_PORTRAIT);
        if (!test(landscape.size() == QSize(480, 320) && landscape.format() == QImage::Format_RGB32
                  && portrait.size() == QSize(320, 480) && portrait.format() == QImage::Format_RGB32,
                  "landscape and portrait images")
            || !test(landscape != previous, "built-in themes have distinct artwork")
            || !test(changedRegions(landscape, landscape).isEmpty(), "unchanged images produce no packets"))
            return 1;
        auto modified = landscape;
        modified.setPixel(479, 319, landscape.pixel(479, 319) ^ 0x00ffffff);
        const auto regions = changedRegions(landscape, modified);
        if (!test(regions == QList<QRect>{QRect(479, 319, 1, 1)}, "single-corner change is tight")
            || !test(bitmapPacket(modified, regions.first()).size() == REVA_COMMAND_SIZE + 2,
                     "single-pixel packet"))
            return 1;
        previous = landscape;
    }

    QFile invalid(storage.filePath(QStringLiteral("invalid.json")));
    if (!invalid.open(QIODevice::WriteOnly))
        return 1;
    invalid.write(R"({"version":1,"name":"Invalid","widgets":[{"type":"text","rect":[479,319,2,2]}]})");
    invalid.close();
    QFile valid(storage.filePath(QStringLiteral("valid.json")));
    if (!valid.open(QIODevice::WriteOnly))
        return 1;
    valid.write(R"({"version":1,"name":"Test","background":"Imported.png","widgets":[{"type":"text","metric":"clock","rect":[10,10,90,20]}]})");
    valid.close();
    const auto png = storage.filePath(QStringLiteral("Imported.png"));
    if (!test(previous.save(png), "save test artwork")
        || !test(!importTheme(invalid.fileName(), path).error.isEmpty(), "reject malformed layout")
        || !test(importTheme(png, path).error.isEmpty(), "import and save a PNG theme")
        || !test(importTheme(valid.fileName(), path).error.isEmpty(), "import JSON and its sidecar PNG")
        || !test(loadThemes(path).size() == 5, "load imported themes from disk"))
        return 1;

    Window window(storage.path(), language, true, true);
    window.show();
    app.processEvents();
    const auto *languagePicker = window.findChild<QComboBox *>(QStringLiteral("interfaceLanguage"));
    if (!test(languagePicker && languagePicker->currentData().toString() == language,
              "language selector displays the effective language"))
        return 1;
    const auto capture = qEnvironmentVariable("TURZX_TEST_SCREENSHOT");
    if (!capture.isEmpty() && !test(window.grab().save(capture), "save window screenshot"))
        return 1;
    return 0;
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("MaarekXL"));
    QCoreApplication::setApplicationName(QStringLiteral("TURZX Dashboard"));
    QCoreApplication::setApplicationVersion(QStringLiteral(TURZX_APP_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("io.github.maarekxl.TurzxDashboard"));
    qRegisterMetaType<Snapshot>();

    if (app.arguments().contains(QStringLiteral("--self-test")))
        QStandardPaths::setTestModeEnabled(true);
    const auto root = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QSettings settings(QDir(root).filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    QString language = preferredLanguage(settings);
    QTranslator dashboard;
    QTranslator qtBase;
    setLanguage(language, dashboard, qtBase);

    QCommandLineParser parser;
    parser.setApplicationDescription(ApplicationText::tr("Desktop dashboard for USBPCMonitor 3.5″ Rev A"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption preview(QStringLiteral("preview-only"),
                                     ApplicationText::tr("Open the dashboard without using the serial port."));
    const QCommandLineOption minimized(QStringLiteral("start-minimized"),
                                       ApplicationText::tr("Start in the system tray when it is available."));
    const QCommandLineOption smoke(QStringLiteral("self-test"),
                                   ApplicationText::tr("Check theme rendering, import and UI without a display."));
    const QCommandLineOption override(QStringLiteral("language"),
                                      ApplicationText::tr("Use English (en) or French (fr) for this session."),
                                      QStringLiteral("en|fr"));
    QCommandLineOption expected(QStringLiteral("expect-language"), QStringLiteral("en|fr"), QStringLiteral("en|fr"));
    expected.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOptions({preview, minimized, smoke, override, expected});
    parser.process(app);
    if (parser.isSet(override)) {
        language = parser.value(override);
        if (!supportedLanguage(language))
            parser.showHelp(2);
        setLanguage(language, dashboard, qtBase);
    }
    if (parser.isSet(smoke))
        return selfTest(app, language, parser.value(expected));

    if (root.isEmpty() || !QDir().mkpath(root)) {
        QMessageBox::critical(nullptr, QStringLiteral("TURZX Dashboard"),
                              ApplicationText::tr("The application data directory is unavailable."));
        return 1;
    }
    QLockFile lock(QDir(root).filePath(QStringLiteral("dashboard.lock")));
    if (!parser.isSet(preview) && !lock.tryLock(0)) {
        const auto message = lock.error() == QLockFile::LockFailedError
            ? ApplicationText::tr("The dashboard is already running. Open it from the system tray or taskbar.")
            : ApplicationText::tr("Could not lock the application data directory.");
        QMessageBox::information(nullptr, QStringLiteral("TURZX Dashboard"), message);
        return 1;
    }
    bool startMinimized = parser.isSet(minimized);
    while (true) {
        QString requestedLanguage;
        int result;
        {
            Window window(root, language, parser.isSet(preview));
            QObject::connect(&window, &Window::languageChanged, &app, [&](const QString &requested) {
                requestedLanguage = requested;
                app.quit();
            });
            if (!startMinimized || !window.hasTray())
                window.show();
            result = app.exec();
        }
        if (!supportedLanguage(requestedLanguage) || requestedLanguage == language)
            return result;
        language = requestedLanguage;
        settings.setValue(QStringLiteral("ui/language"), language);
        settings.sync();
        setLanguage(language, dashboard, qtBase);
        startMinimized = false;
    }
}
