#pragma once

#include "reva.h"
#include <QImage>
#include <QList>
#include <QObject>

class QSerialPort;
class QTimer;

QSize displaySize(int orientation);
QList<QRect> changedRegions(const QImage &previous, const QImage &next);
QByteArray bitmapPacket(const QImage &image, const QRect &area);

class TurzxDisplay : public QObject
{
    Q_OBJECT
public slots:
    void start();
    void configure(const QString &port, int orientation, int brightness, bool powered);
    void submit(const QImage &frame, bool forceFull);
    void clear();
    void resume();
    void reset();
    void stop();

signals:
    void statusChanged(const QString &status, bool connected);

private:
    enum class State { Disconnected, Handshake, Ready };
    void probe();
    void portError();
    void readReply();
    void finishHandshake();
    void disconnectPort(const QString &reason, int retryMs = 1800);
    void report(const QString &status, bool connected);
    void pump();
    void beginTransfer(QList<QByteArray> blocks, const QImage &frame = {});
    void writeNextBlock();
    void written(qint64 count);

    QSerialPort *serial_ = nullptr;
    QTimer *probeTimer_ = nullptr;
    QTimer *timeout_ = nullptr;
    State state_ = State::Disconnected;
    QString portOverride_;
    QString openedWithOverride_;
    QString lastStatus_;
    bool lastConnected_ = false;
    bool powered_ = true;
    bool paused_ = false;
    bool clearPending_ = false;
    bool resetPending_ = false;
    bool resetting_ = false;
    bool handlingError_ = false;
    bool stopping_ = false;
    int brightness_ = 30;
    int orientation_ = REVA_LANDSCAPE;
    int appliedPower_ = -1;
    int appliedBrightness_ = -1;
    int appliedOrientation_ = -1;
    QByteArray reply_;
    QList<QByteArray> outgoing_;
    qint64 remaining_ = 0;
    QImage latest_;
    QImage shown_;
    QImage sending_;
};
