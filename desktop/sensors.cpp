#include "sensors.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QProcess>
#include <QStorageInfo>
#include <QSysInfo>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <powrprof.h>
#endif

namespace {
constexpr double gib = 1024.0 * 1024 * 1024;
constexpr double mib = 1024.0 * 1024;

struct Times {
    quint64 idle = 0;
    quint64 total = 0;
};

struct Network {
    quint64 in = 0;
    quint64 out = 0;
    bool valid = false;
};

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.read(256 * 1024);
}

void ram(Snapshot &out, quint64 total, quint64 available)
{
    if (!total || available > total)
        return;
    out.numbers.insert(QStringLiteral("ram_percent"), 100.0 * (total - available) / total);
    out.numbers.insert(QStringLiteral("ram_used"), (total - available) / gib);
    out.numbers.insert(QStringLiteral("ram_total"), total / gib);
}

void addUptime(Snapshot &out, qint64 seconds)
{
    if (seconds < 0)
        return;
    out.text.insert(QStringLiteral("uptime"), QStringLiteral("%1h %2m").arg(seconds / 3600)
                    .arg((seconds / 60) % 60, 2, 10, QLatin1Char('0')));
}

#ifdef Q_OS_WIN
quint64 ticks(const FILETIME &time)
{
    return (quint64(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}

Times cpuTimes()
{
    FILETIME idle, kernel, user;
    if (!GetSystemTimes(&idle, &kernel, &user))
        return {};
    return {ticks(idle), ticks(kernel) + ticks(user)};
}

Network network()
{
    PMIB_IF_TABLE2 table;
    if (GetIfTable2(&table) != NO_ERROR)
        return {};
    Network result{0, 0, true};
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto &entry = table->Table[i];
        if (entry.Type == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;
        result.in += entry.InOctets;
        result.out += entry.OutOctets;
    }
    FreeMibTable(table);
    return result;
}

QString cpuName()
{
    wchar_t buffer[256] = {};
    DWORD size = sizeof(buffer);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                     L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_SUCCESS)
        return QString::fromWCharArray(buffer).simplified();
    return {};
}

QString windowsSystemDirectory()
{
    wchar_t buffer[MAX_PATH] = {};
    const auto size = GetSystemDirectoryW(buffer, MAX_PATH);
    return size && size < MAX_PATH ? QString::fromWCharArray(buffer, int(size)) : QString();
}

void readSystem(Snapshot &out)
{
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory))
        ram(out, memory.ullTotalPhys, memory.ullAvailPhys);
    addUptime(out, qint64(GetTickCount64() / 1000));

    struct ProcessorPower {
        ULONG index, maxMhz, currentMhz, limitMhz, maxIdle, currentIdle;
    };
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    QList<ProcessorPower> processors(system.dwNumberOfProcessors);
    if (CallNtPowerInformation(ProcessorInformation, nullptr, 0, processors.data(),
                               ULONG(processors.size() * sizeof(ProcessorPower))) == 0) {
        double sum = 0;
        for (const auto &processor : processors)
            sum += processor.currentMhz;
        if (sum > 0 && !processors.isEmpty())
            out.numbers.insert(QStringLiteral("cpu_clock"), sum / processors.size() / 1000);
    }
}
#else
Times cpuTimes()
{
    const auto fields = readFile(QStringLiteral("/proc/stat")).split('\n').value(0).simplified().split(' ');
    if (fields.size() < 5)
        return {};
    Times result;
    for (qsizetype i = 1; i < qMin(qsizetype(9), fields.size()); ++i)
        result.total += fields.at(i).toULongLong();
    result.idle = fields.value(4).toULongLong() + fields.value(5).toULongLong();
    return result;
}

Network network()
{
    const auto data = readFile(QStringLiteral("/proc/net/dev"));
    Network result{0, 0, !data.isEmpty()};
    for (const auto &line : data.split('\n')) {
        const auto separator = line.indexOf(':');
        if (separator < 0 || line.first(separator).trimmed() == "lo")
            continue;
        const auto values = line.sliced(separator + 1).simplified().split(' ');
        result.in += values.value(0).toULongLong();
        result.out += values.value(8).toULongLong();
    }
    return result;
}

QString cpuName()
{
    for (const auto &line : readFile(QStringLiteral("/proc/cpuinfo")).split('\n')) {
        const auto separator = line.indexOf(':');
        if (separator > 0 && line.first(separator).trimmed() == "model name")
            return QString::fromUtf8(line.sliced(separator + 1).trimmed());
    }
    return QSysInfo::currentCpuArchitecture();
}

void readSystem(Snapshot &out)
{
    quint64 total = 0, available = 0;
    for (const auto &line : readFile(QStringLiteral("/proc/meminfo")).split('\n')) {
        if (line.startsWith("MemTotal:"))
            total = line.simplified().split(' ').value(1).toULongLong() * 1024;
        else if (line.startsWith("MemAvailable:"))
            available = line.simplified().split(' ').value(1).toULongLong() * 1024;
    }
    if (available)
        ram(out, total, available);
    bool ok = false;
    const auto seconds = readFile(QStringLiteral("/proc/uptime")).split(' ').value(0).toDouble(&ok);
    if (ok)
        addUptime(out, qint64(seconds));
    const auto khz = readFile(QStringLiteral("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")).toDouble(&ok);
    if (ok && khz > 0)
        out.numbers.insert(QStringLiteral("cpu_clock"), khz / 1000000.0);
}

void readHwmon(Snapshot &out)
{
    const QDir root(QStringLiteral("/sys/class/hwmon"));
    int tempRank = 0;
    for (const auto &name : root.entryList({QStringLiteral("hwmon*")}, QDir::Dirs)) {
        const QDir device(root.filePath(name));
        const QByteArray driver = readFile(device.filePath(QStringLiteral("name"))).trimmed();
        const bool cpu = driver == "coretemp" || driver == "k10temp" || driver == "zenpower"
                         || driver == "cpu_thermal" || driver == "k8temp";
        for (const auto &file : device.entryList({QStringLiteral("temp*_input"), QStringLiteral("power*_input"),
                                                 QStringLiteral("power*_average"), QStringLiteral("fan*_input")},
                                                QDir::Files)) {
            const auto prefix = file.left(file.indexOf(QLatin1Char('_')));
            const auto label = readFile(device.filePath(prefix + QStringLiteral("_label"))).trimmed().toLower();
            bool ok = false;
            const auto raw = readFile(device.filePath(file)).toDouble(&ok);
            if (!ok)
                continue;
            if (cpu && prefix.startsWith(QStringLiteral("temp"))) {
                const int rank = label.contains("package") || label == "tdie" ? 3 : label == "tctl" ? 2 : 1;
                if (rank > tempRank) {
                    out.numbers.insert(QStringLiteral("cpu_temp"), raw / 1000.0);
                    tempRank = rank;
                }
            } else if (cpu && prefix.startsWith(QStringLiteral("power")) && (label.contains("package") || prefix == "power1")) {
                out.numbers.insert(QStringLiteral("cpu_power"), raw / 1000000.0);
            } else if (prefix.startsWith(QStringLiteral("fan")) && label.contains("cpu")) {
                out.numbers.insert(QStringLiteral("cpu_fan"), raw);
            }
        }
    }
}
#endif
}

struct Sensors::Nvml {
    QLibrary library;
    void *device = nullptr;
    bool initialized = false;

    using Query = int (*)(void *, unsigned *);
    using IndexedQuery = int (*)(void *, unsigned, unsigned *);
    struct Usage { unsigned gpu, memory; };
    struct Memory { unsigned long long total, free, used; };

    template <typename Function>
    Function find(const char *name)
    {
        return reinterpret_cast<Function>(library.resolve(name));
    }

    Nvml()
    {
#ifdef Q_OS_WIN
        const auto system = windowsSystemDirectory();
        const auto programs = qEnvironmentVariable("ProgramW6432", qEnvironmentVariable("ProgramFiles"));
        const QStringList candidates = {system.isEmpty() ? QString() : QDir(system).filePath(QStringLiteral("nvml.dll")),
                                        programs.isEmpty() ? QString() : QDir(programs).filePath(QStringLiteral("NVIDIA Corporation/NVSMI/nvml.dll"))};
        for (const auto &path : candidates) {
            if (!QFileInfo::exists(path))
                continue;
            library.setFileName(path);
            if (library.load())
                break;
        }
#else
        library.setFileNameAndVersion(QStringLiteral("nvidia-ml"), 1);
        library.load();
#endif
        if (!library.isLoaded())
            return;
        const auto init = find<int (*)()>("nvmlInit_v2");
        const auto getDevice = find<int (*)(unsigned, void **)>("nvmlDeviceGetHandleByIndex_v2");
        if (!init || init() != 0)
            return;
        initialized = true;
        if (getDevice && getDevice(0, &device) != 0)
            device = nullptr;
    }

    ~Nvml()
    {
        if (initialized) {
            if (const auto shutdown = find<int (*)()>("nvmlShutdown"))
                shutdown();
        }
    }

    void read(Snapshot &out)
    {
        if (!device)
            return;
        char name[96] = {};
        const auto getName = find<int (*)(void *, char *, unsigned)>("nvmlDeviceGetName");
        if (getName && getName(device, name, sizeof(name)) == 0)
            out.text.insert(QStringLiteral("gpu_name"), QString::fromUtf8(name));
        Usage usage{};
        const auto getUsage = find<int (*)(void *, Usage *)>("nvmlDeviceGetUtilizationRates");
        if (getUsage && getUsage(device, &usage) == 0)
            out.numbers.insert(QStringLiteral("gpu_usage"), usage.gpu);
        Memory memory{};
        const auto getMemory = find<int (*)(void *, Memory *)>("nvmlDeviceGetMemoryInfo");
        if (getMemory && getMemory(device, &memory) == 0 && memory.total) {
            out.numbers.insert(QStringLiteral("vram_used"), memory.used / gib);
            out.numbers.insert(QStringLiteral("vram_total"), memory.total / gib);
            out.numbers.insert(QStringLiteral("vram_percent"), 100.0 * memory.used / memory.total);
        }
        unsigned value = 0;
        const auto temperature = find<IndexedQuery>("nvmlDeviceGetTemperature");
        if (temperature && temperature(device, 0, &value) == 0)
            out.numbers.insert(QStringLiteral("gpu_temp"), value);
        const auto clock = find<IndexedQuery>("nvmlDeviceGetClockInfo");
        if (clock && clock(device, 0, &value) == 0)
            out.numbers.insert(QStringLiteral("gpu_clock"), value);
        const auto power = find<Query>("nvmlDeviceGetPowerUsage");
        if (power && power(device, &value) == 0)
            out.numbers.insert(QStringLiteral("gpu_power"), value / 1000.0);
        const auto fan = find<Query>("nvmlDeviceGetFanSpeed");
        if (fan && fan(device, &value) == 0)
            out.numbers.insert(QStringLiteral("gpu_fan"), value);
    }
};

Sensors::Sensors(QObject *parent) : QObject(parent) {}
Sensors::~Sensors() = default;

void Sensors::start()
{
    clock_.start();
    cpuName_ = cpuName();
    nvml_ = std::make_unique<Nvml>();
#ifdef Q_OS_WIN
    const QDir app(QCoreApplication::applicationDirPath());
    const auto script = app.filePath(QStringLiteral("read-lhm.ps1"));
    const auto library = app.filePath(QStringLiteral("LibreHardwareMonitor/LibreHardwareMonitorLib.dll"));
    const auto system = windowsSystemDirectory();
    if (!system.isEmpty() && QFileInfo::exists(script) && QFileInfo::exists(library)) {
        lhm_ = new QProcess(this);
        lhm_->setStandardErrorFile(QProcess::nullDevice());
        lhm_->setCreateProcessArgumentsModifier([](auto *arguments) { arguments->flags |= CREATE_NO_WINDOW; });
        connect(lhm_, &QProcess::readyReadStandardOutput, this, [this] {
            while (lhm_->canReadLine()) {
                const auto payload = QJsonDocument::fromJson(lhm_->readLine()).object();
                if (payload.isEmpty())
                    continue;
                hardware_.clear();
                for (auto it = payload.begin(); it != payload.end(); ++it) {
                    if (it.value().isDouble())
                        hardware_.insert(it.key(), it.value().toDouble());
                }
                lastHardwareTime_ = clock_.elapsed();
            }
        });
        lhm_->start(QDir(system).filePath(QStringLiteral("WindowsPowerShell/v1.0/powershell.exe")),
                    {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-File"),
                     script, QStringLiteral("-Library"), library, QStringLiteral("-ParentId"),
                     QString::number(QCoreApplication::applicationPid())});
    }
#endif
    sample();
}

void Sensors::sample()
{
    const auto current = QDateTime::currentDateTime();
    Snapshot out;
    out.text.insert(QStringLiteral("clock"), current.toString(QStringLiteral("HH:mm:ss")));
    out.text.insert(QStringLiteral("date"), current.toString(QStringLiteral("dd MMM yyyy")).toUpper());
    out.text.insert(QStringLiteral("host"), QSysInfo::machineHostName());
    out.text.insert(QStringLiteral("os"), QSysInfo::prettyProductName());
    if (!cpuName_.isEmpty())
        out.text.insert(QStringLiteral("cpu_name"), cpuName_);

    readSystem(out);
    const auto cpu = cpuTimes();
    if (lastCpuTotal_ && cpu.total > lastCpuTotal_ && cpu.idle >= lastCpuIdle_) {
        const auto busy = 1.0 - double(cpu.idle - lastCpuIdle_) / double(cpu.total - lastCpuTotal_);
        out.numbers.insert(QStringLiteral("cpu_usage"), qBound(0.0, 100.0 * busy, 100.0));
    }
    lastCpuIdle_ = cpu.idle;
    lastCpuTotal_ = cpu.total;

    const auto storage = QStorageInfo::root();
    const auto capacity = storage.bytesTotal();
    const auto available = storage.bytesAvailable();
    if (storage.isReady() && capacity > 0 && available >= 0 && available <= capacity) {
        out.numbers.insert(QStringLiteral("disk_usage"), 100.0 * (capacity - available) / capacity);
        out.numbers.insert(QStringLiteral("disk_used"), (capacity - available) / gib);
        out.numbers.insert(QStringLiteral("disk_total"), capacity / gib);
    }
    const qint64 elapsed = clock_.elapsed();
    const auto traffic = network();
    if (traffic.valid) {
        if (lastNetworkTime_ >= 0 && elapsed > lastNetworkTime_) {
            const auto seconds = double(elapsed - lastNetworkTime_) / 1000.0;
            if (traffic.in >= lastNetworkIn_)
                out.numbers.insert(QStringLiteral("net_down"), (traffic.in - lastNetworkIn_) / seconds / mib);
            if (traffic.out >= lastNetworkOut_)
                out.numbers.insert(QStringLiteral("net_up"), (traffic.out - lastNetworkOut_) / seconds / mib);
        }
        lastNetworkTime_ = elapsed;
        lastNetworkIn_ = traffic.in;
        lastNetworkOut_ = traffic.out;
    }

#ifdef Q_OS_WIN
    if (lastHardwareTime_ >= 0 && elapsed - lastHardwareTime_ < 5000) {
        for (auto it = hardware_.cbegin(); it != hardware_.cend(); ++it)
            out.numbers.insert(it.key(), it.value());
    }
#else
    readHwmon(out);
    bool energyOk = false;
    const auto energy = readFile(QStringLiteral("/sys/class/powercap/intel-rapl:0/energy_uj")).toULongLong(&energyOk);
    if (energyOk) {
        if (!out.numbers.contains(QStringLiteral("cpu_power")) && lastEnergyTime_ >= 0
            && elapsed > lastEnergyTime_ && energy >= lastEnergy_)
            out.numbers.insert(QStringLiteral("cpu_power"),
                               double(energy - lastEnergy_) / (1000.0 * (elapsed - lastEnergyTime_)));
        lastEnergy_ = energy;
        lastEnergyTime_ = elapsed;
    }
#endif
    if (nvml_)
        nvml_->read(out);
    emit sampled(out);
}

Snapshot Sensors::demo()
{
    return {
        {{QStringLiteral("cpu_usage"), 36}, {QStringLiteral("cpu_temp"), 52}, {QStringLiteral("cpu_power"), 42},
         {QStringLiteral("cpu_clock"), 4.65}, {QStringLiteral("cpu_fan"), 1298},
         {QStringLiteral("gpu_usage"), 62}, {QStringLiteral("gpu_temp"), 54}, {QStringLiteral("gpu_power"), 78.3},
         {QStringLiteral("gpu_clock"), 1770}, {QStringLiteral("gpu_fan"), 42},
         {QStringLiteral("ram_percent"), 32}, {QStringLiteral("ram_used"), 10.2}, {QStringLiteral("ram_total"), 32},
         {QStringLiteral("vram_percent"), 18}, {QStringLiteral("vram_used"), 2.1}, {QStringLiteral("vram_total"), 12},
         {QStringLiteral("disk_usage"), 36}, {QStringLiteral("disk_used"), 346}, {QStringLiteral("disk_total"), 953},
         {QStringLiteral("net_down"), 12.4}, {QStringLiteral("net_up"), 2.7}},
        {{QStringLiteral("cpu_name"), QStringLiteral("Intel Core i5-13600K")},
         {QStringLiteral("gpu_name"), QStringLiteral("NVIDIA RTX 4070")},
         {QStringLiteral("host"), QStringLiteral("TURZX-DASHBOARD")}, {QStringLiteral("os"), QStringLiteral("Desktop")},
         {QStringLiteral("date"), QStringLiteral("04 DEC 2026")}, {QStringLiteral("clock"), QStringLiteral("23:29:30")},
         {QStringLiteral("uptime"), QStringLiteral("04h 27m")}}
    };
}
