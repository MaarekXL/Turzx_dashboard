#include "display.h"
#include <QFileInfo>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QTimer>
#include <algorithm>
#include <cstring>

namespace {
QByteArray command(enum reva_command id)
{
    QByteArray data(REVA_COMMAND_SIZE, Qt::Uninitialized);
    reva_command(reinterpret_cast<uint8_t *>(data.data()), id, 0, 0, 0, 0);
    return data;
}

QByteArray orientationCommand(int orientation)
{
    QByteArray data(REVA_ORIENTATION_SIZE, Qt::Uninitialized);
    reva_orientation(reinterpret_cast<uint8_t *>(data.data()), static_cast<enum reva_orientation>(orientation));
    return data;
}

QByteArray brightnessCommand(int brightness)
{
    QByteArray data(REVA_COMMAND_SIZE, Qt::Uninitialized);
    reva_brightness(reinterpret_cast<uint8_t *>(data.data()), unsigned(brightness));
    return data;
}

QString autoPort(const QList<QSerialPortInfo> &ports)
{
    QStringList exact;
    QStringList compatible;
    for (const auto &port : ports) {
        if (port.serialNumber() == QStringLiteral("USB35INCHIPSV2"))
            exact.append(port.portName());
        else if (port.hasVendorIdentifier() && port.hasProductIdentifier()
                 && port.vendorIdentifier() == 0x1a86 && port.productIdentifier() == 0x5722)
            compatible.append(port.portName());
    }
    const auto &candidates = exact.isEmpty() ? compatible : exact;
    return candidates.size() == 1 ? candidates.first() : QString();
}
}

QSize displaySize(int orientation)
{
    return orientation >= REVA_LANDSCAPE ? QSize(480, 320) : QSize(320, 480);
}

QList<QRect> changedRegions(const QImage &previous, const QImage &next)
{
    if (previous.size() != next.size() || previous.format() != next.format())
        return {next.rect()};
    // Scan small tiles, then merge adjacent dirty tiles on each row.
    // Rectangles stay tight even when separate widgets update simultaneously.
    constexpr int tileWidth = 48;
    constexpr int tileHeight = 32;
    QList<QRect> regions;
    qsizetype bytes = 0;
    for (int top = 0; top < next.height(); top += tileHeight) {
        QRect run;
        const int bottom = qMin(top + tileHeight, next.height());
        for (int left = 0; left < next.width(); left += tileWidth) {
            const int right = qMin(left + tileWidth, next.width());
            QRect dirty;
            for (int y = top; y < bottom; ++y) {
                const auto *old = reinterpret_cast<const QRgb *>(previous.constScanLine(y));
                const auto *current = reinterpret_cast<const QRgb *>(next.constScanLine(y));
                if (std::memcmp(old + left, current + left, size_t(right - left) * sizeof(QRgb)) == 0)
                    continue;
                int first = left;
                int last = right - 1;
                while (old[first] == current[first])
                    ++first;
                while (old[last] == current[last])
                    --last;
                dirty |= QRect(first, y, last - first + 1, 1);
            }
            if (dirty.isValid()) {
                run |= dirty;
            } else if (run.isValid()) {
                regions.append(run);
                run = {};
            }
        }
        if (run.isValid())
            regions.append(run);
    }
    for (const auto &rect : regions)
        bytes += rect.width() * rect.height() * 2 + REVA_COMMAND_SIZE;
    if (bytes >= next.width() * next.height() * 2 + REVA_COMMAND_SIZE)
        return {next.rect()};
    return regions;
}

QByteArray bitmapPacket(const QImage &image, const QRect &area)
{
    QByteArray packet(REVA_COMMAND_SIZE + area.width() * area.height() * 2, Qt::Uninitialized);
    auto *data = reinterpret_cast<uint8_t *>(packet.data());
    reva_command(data, REVA_BITMAP, unsigned(area.left()), unsigned(area.top()),
                 unsigned(area.right()), unsigned(area.bottom()));
    data += REVA_COMMAND_SIZE;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        reva_rgb565_row(data, row + area.left(), size_t(area.width()));
        data += area.width() * 2;
    }
    return packet;
}

void TurzxDisplay::start()
{
    serial_ = new QSerialPort(this);
    timeout_ = new QTimer(this);
    timeout_->setSingleShot(true);
    probeTimer_ = new QTimer(this);
    probeTimer_->setSingleShot(true);
    connect(probeTimer_, &QTimer::timeout, this, &TurzxDisplay::probe);
    connect(timeout_, &QTimer::timeout, this, [this] {
        if (resetting_)
            disconnectPort(tr("Resetting display…"), 5000);
        else if (state_ == State::Handshake)
            disconnectPort(tr("No valid response from a 3.5″ Rev A display"));
        else
            disconnectPort(tr("Display write timed out"));
    });
    connect(serial_, &QSerialPort::readyRead, this, &TurzxDisplay::readReply);
    connect(serial_, &QSerialPort::bytesWritten, this, &TurzxDisplay::written);
    connect(serial_, &QSerialPort::errorOccurred, this, &TurzxDisplay::portError);
    probeTimer_->start(0);
}

void TurzxDisplay::configure(const QString &port, int orientation, int brightness, bool powered)
{
    const bool portChanged = port != portOverride_;
    if (powered && !powered_) {
        paused_ = false;
        clearPending_ = false;
    }
    portOverride_ = port;
    orientation_ = orientation;
    brightness_ = brightness;
    powered_ = powered;
    if (portChanged && state_ == State::Disconnected && !resetting_)
        probeTimer_->start(0);
    pump();
}

void TurzxDisplay::submit(const QImage &frame, bool forceFull)
{
    latest_ = frame;
    if (forceFull) {
        shown_ = {};
        sending_ = {};
    }
    pump();
}

void TurzxDisplay::clear()
{
    paused_ = true;
    clearPending_ = true;
    pump();
}

void TurzxDisplay::resume()
{
    paused_ = false;
    clearPending_ = false;
    shown_ = {};
    pump();
}

void TurzxDisplay::reset()
{
    if (state_ != State::Ready)
        return;
    paused_ = false;
    clearPending_ = false;
    resetPending_ = true;
    pump();
}

void TurzxDisplay::probe()
{
    const auto ports = QSerialPortInfo::availablePorts();
    if (state_ != State::Disconnected) {
        const auto opened = serial_->portName();
#ifdef Q_OS_LINUX
        const bool present = QFileInfo::exists(opened.startsWith(QLatin1Char('/'))
                                               ? opened : QStringLiteral("/dev/") + opened);
#else
        const bool present = std::any_of(ports.cbegin(), ports.cend(), [&opened](const auto &port) {
            return port.portName() == opened;
        });
#endif
        if (!resetting_ && state_ == State::Ready && !present) {
            disconnectPort(tr("Display unplugged"));
        } else {
            probeTimer_->start(2000);
        }
        return;
    }
    resetting_ = false;

    const QString port = portOverride_.isEmpty() ? autoPort(ports) : portOverride_;
    if (port.isEmpty()) {
        report(tr("Waiting for TURZX · select a port if several displays are connected"), false);
        probeTimer_->start(2000);
        return;
    }
    serial_->setPortName(port);
    const bool opened = serial_->setBaudRate(QSerialPort::Baud115200)
                        && serial_->setDataBits(QSerialPort::Data8)
                        && serial_->setParity(QSerialPort::NoParity)
                        && serial_->setStopBits(QSerialPort::OneStop)
                        && serial_->setFlowControl(QSerialPort::HardwareControl)
                        && serial_->open(QIODevice::ReadWrite);
    if (!opened) {
        disconnectPort(tr("Cannot open %1 · %2").arg(port, serial_->errorString()));
        return;
    }
    openedWithOverride_ = portOverride_;
    state_ = State::Handshake;
    reply_.clear();
    serial_->clear(QSerialPort::AllDirections);
    if (state_ != State::Handshake)
        return;
    report(tr("Identifying display on %1…").arg(port), false);
    remaining_ = REVA_COMMAND_SIZE;
    timeout_->start(1800);
    if (serial_->write(QByteArray(REVA_COMMAND_SIZE, char(REVA_HELLO))) != REVA_COMMAND_SIZE
        && state_ == State::Handshake)
        disconnectPort(tr("Could not send display identification request"));
}

void TurzxDisplay::readReply()
{
    const QByteArray data = serial_->readAll();
    if (state_ != State::Handshake)
        return;
    reply_.append(data);
    if (reply_.size() < REVA_COMMAND_SIZE)
        return;
    if (!reva_is_usbmonitor_35(reinterpret_cast<const uint8_t *>(reply_.constData()),
                              size_t(reply_.size()))) {
        disconnectPort(tr("Unsupported display on %1 · expected USBPCMonitor 3.5″ Rev A")
                       .arg(serial_->portName()));
        return;
    }
    finishHandshake();
}

void TurzxDisplay::finishHandshake()
{
    if (remaining_ || reply_.size() != REVA_COMMAND_SIZE)
        return;
    timeout_->stop();
    state_ = State::Ready;
    probeTimer_->start(2000);
    pump();
}

void TurzxDisplay::portError()
{
    if (handlingError_ || stopping_ || state_ == State::Disconnected
        || serial_->error() == QSerialPort::NoError || resetting_)
        return;
    disconnectPort(tr("Display link lost · %1").arg(serial_->errorString()));
}

void TurzxDisplay::disconnectPort(const QString &reason, int retryMs)
{
    handlingError_ = true;
    state_ = State::Disconnected;
    timeout_->stop();
    serial_->close();
    outgoing_.clear();
    remaining_ = 0;
    resetPending_ = false;
    shown_ = {};
    sending_ = {};
    appliedPower_ = appliedBrightness_ = appliedOrientation_ = -1;
    report(reason, false);
    handlingError_ = false;
    if (!stopping_)
        probeTimer_->start(retryMs);
}

void TurzxDisplay::stop()
{
    stopping_ = true;
    probeTimer_->stop();
    disconnectPort(QString());
}

void TurzxDisplay::report(const QString &status, bool connected)
{
    if (stopping_ || (status == lastStatus_ && connected == lastConnected_))
        return;
    lastStatus_ = status;
    lastConnected_ = connected;
    emit statusChanged(status, connected);
}

void TurzxDisplay::pump()
{
    if (state_ != State::Ready || remaining_ || resetting_)
        return;
    if (openedWithOverride_ != portOverride_) {
        disconnectPort(tr("Changing serial port…"), 0);
        return;
    }
    const QString port = serial_->portName();
    if (resetPending_) {
        resetting_ = true;
        // Keep the timeout active in case the device disappears before a write completion.
        beginTransfer({command(REVA_RESET)});
        return;
    }

    QList<QByteArray> blocks;
    if (appliedOrientation_ != orientation_) {
        blocks.append(orientationCommand(orientation_));
        appliedOrientation_ = orientation_;
        shown_ = {};
    }
    if (appliedBrightness_ != brightness_) {
        blocks.append(brightnessCommand(brightness_));
        appliedBrightness_ = brightness_;
    }
    if (appliedPower_ != int(powered_)) {
        blocks.append(command(powered_ ? REVA_SCREEN_ON : REVA_SCREEN_OFF));
        appliedPower_ = int(powered_);
        shown_ = {};
    }
    if (clearPending_ || (paused_ && !blocks.isEmpty() && shown_.isNull())) {
        blocks.append(orientationCommand(REVA_PORTRAIT));
        blocks.append(command(REVA_CLEAR));
        blocks.append(orientationCommand(orientation_));
        clearPending_ = false;
        shown_ = {};
    }
    report(!powered_ ? tr("%1 · Screen off").arg(port)
                     : paused_ ? tr("%1 · Dashboard paused").arg(port)
                               : tr("%1 · TURZX connected").arg(port), true);

    QImage frame;
    if (powered_ && !paused_ && latest_.size() == displaySize(orientation_)) {
        const auto regions = changedRegions(shown_, latest_);
        for (const auto &rect : regions) {
            const auto packet = bitmapPacket(latest_, rect);
            blocks.append(packet.first(REVA_COMMAND_SIZE));
            const int chunkSize = latest_.width() * 8;
            for (qsizetype offset = REVA_COMMAND_SIZE; offset < packet.size(); offset += chunkSize)
                blocks.append(packet.mid(offset, chunkSize));
        }
        if (!regions.isEmpty())
            frame = latest_;
    }
    if (!blocks.isEmpty())
        beginTransfer(std::move(blocks), frame);
}

void TurzxDisplay::beginTransfer(QList<QByteArray> blocks, const QImage &frame)
{
    outgoing_ = std::move(blocks);
    sending_ = frame;
    writeNextBlock();
}

void TurzxDisplay::writeNextBlock()
{
    if (outgoing_.isEmpty()) {
        timeout_->stop();
        if (resetting_) {
            disconnectPort(tr("Resetting display…"), 5000);
            return;
        }
        if (!sending_.isNull())
            shown_ = std::move(sending_);
        pump();
        return;
    }
    const QByteArray next = outgoing_.takeFirst();
    remaining_ = next.size();
    timeout_->start(resetting_ ? 1500 : 4000);
    if (serial_->write(next) != next.size() && state_ == State::Ready)
        disconnectPort(resetting_ ? tr("Resetting display…") : tr("Could not write to display"),
                       resetting_ ? 5000 : 1800);
}

void TurzxDisplay::written(qint64 count)
{
    if (state_ == State::Disconnected || !remaining_)
        return;
    remaining_ -= count;
    if (remaining_ <= 0) {
        remaining_ = 0;
        if (state_ == State::Handshake)
            finishHandshake();
        else
            writeNextBlock();
    }
}
