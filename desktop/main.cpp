#include "display.h"
#include "themes.h"
#include "window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace {
bool test(bool condition, const char *description)
{
    if (!condition)
        qCritical("Self-test failed: %s", description);
    return condition;
}

int selfTest(QApplication &app)
{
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

    Window window(storage.path(), true, true);
    window.show();
    app.processEvents();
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
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QApplication::setDesktopFileName(QStringLiteral("io.github.maarekxl.TurzxDashboard"));
    qRegisterMetaType<Snapshot>();

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Desktop dashboard for USBPCMonitor 3.5″ Rev A"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption preview(QStringLiteral("preview-only"),
                                     QStringLiteral("Open the dashboard without using the serial port."));
    const QCommandLineOption minimized(QStringLiteral("start-minimized"),
                                       QStringLiteral("Start in the system tray when it is available."));
    const QCommandLineOption smoke(QStringLiteral("self-test"),
                                   QStringLiteral("Check theme rendering, import and UI without a display."));
    parser.addOptions({preview, minimized, smoke});
    parser.process(app);
    if (parser.isSet(smoke))
        return selfTest(app);

    const auto root = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (root.isEmpty() || !QDir().mkpath(root)) {
        QMessageBox::critical(nullptr, QStringLiteral("TURZX Dashboard"),
                              QStringLiteral("The application data directory is unavailable."));
        return 1;
    }
    QLockFile lock(QDir(root).filePath(QStringLiteral("dashboard.lock")));
    if (!parser.isSet(preview) && !lock.tryLock(0)) {
        const auto message = lock.error() == QLockFile::LockFailedError
            ? QStringLiteral("The dashboard is already running. Open it from the system tray or taskbar.")
            : QStringLiteral("Could not lock the application data directory.");
        QMessageBox::information(nullptr, QStringLiteral("TURZX Dashboard"), message);
        return 1;
    }
    Window window(root, parser.isSet(preview));
    if (!parser.isSet(minimized) || !window.hasTray())
        window.show();
    return app.exec();
}
