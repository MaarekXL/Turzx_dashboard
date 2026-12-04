#include "display.h"
#include <QCoreApplication>
#include <QDebug>
#include <QSocketNotifier>
#include <unistd.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 2)
        return 2;
    const auto port = QString::fromLocal8Bit(argv[1]);
    TurzxDisplay display;
    QObject::connect(&display, &TurzxDisplay::statusChanged, &app, [](const auto &message, bool) {
        qInfo().noquote() << message;
    });
    display.start();
    int brightness = 30;
    bool powered = true;
    display.configure(port, REVA_LANDSCAPE, brightness, powered);
    QImage frame(480, 320, QImage::Format_RGB32);
    frame.fill(qRgb(255, 0, 0));
    display.submit(frame, true);
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&] {
        char command;
        if (read(STDIN_FILENO, &command, 1) != 1 || command == 'Q') {
            display.stop();
            app.quit();
        } else if (command == '0' || command == '1') {
            powered = command == '1';
            display.configure(port, REVA_LANDSCAPE, brightness, powered);
        } else if (command == 'B') {
            brightness = 45;
            display.configure(port, REVA_LANDSCAPE, brightness, powered);
        } else if (command == 'P') {
            frame.setPixel(479, 319, qRgb(0, 255, 0));
            display.submit(frame, false);
        } else if (command == 'C') {
            display.clear();
        } else if (command == 'U') {
            display.resume();
        } else if (command == 'R') {
            display.reset();
        }
    });
    return app.exec();
}
