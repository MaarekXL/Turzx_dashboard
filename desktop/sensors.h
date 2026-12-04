#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <memory>

class QProcess;

struct GpuReading {
    QString key;
    QString name;
    QString vendor;
    QHash<QString, double> numbers;
};

struct Snapshot {
    QHash<QString, double> numbers;
    QHash<QString, QString> text;
    QList<GpuReading> gpus;
};

QString applyGpuReading(Snapshot &snapshot, const QString &preferredKey);

class Sensors : public QObject
{
    Q_OBJECT
public:
    explicit Sensors(QObject *parent = nullptr);
    ~Sensors() override;
    static Snapshot demo();

public slots:
    void start();
    void sample();

signals:
    void sampled(const Snapshot &snapshot);

private:
    struct Nvml;
    std::unique_ptr<Nvml> nvml_;
    QElapsedTimer clock_;
    qint64 lastNetworkTime_ = -1;
    quint64 lastNetworkIn_ = 0;
    quint64 lastNetworkOut_ = 0;
    quint64 lastCpuIdle_ = 0;
    quint64 lastCpuTotal_ = 0;
    quint64 lastEnergy_ = 0;
    qint64 lastEnergyTime_ = -1;
    QProcess *lhm_ = nullptr;
    Snapshot hardware_;
    qint64 lastHardwareTime_ = -1;
    QString cpuName_;
};

Q_DECLARE_METATYPE(Snapshot)
