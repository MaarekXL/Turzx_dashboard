#include "window.h"
#include "display.h"
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSerialPortInfo>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#endif

namespace {
QIcon displayIcon()
{
    QPixmap icon(64, 64);
    icon.fill(Qt::transparent);
    QPainter painter(&icon);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#182a31"));
    painter.drawRoundedRect(QRectF(1, 1, 62, 62), 14, 14);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor("#7de9c4"), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawRoundedRect(QRectF(12, 14, 40, 29), 4, 4);
    painter.drawPolyline(QPolygonF({{18, 30}, {25, 30}, {29, 22}, {35, 36}, {39, 29}, {46, 29}}));
    painter.drawLine(QPointF(26, 50), QPointF(38, 50));
    return QIcon(icon);
}

QFrame *card()
{
    auto *frame = new QFrame;
    frame->setObjectName(QStringLiteral("card"));
    return frame;
}

QLabel *heading(const QString &text)
{
    auto *label = new QLabel(text);
    label->setProperty("role", "section");
    return label;
}

class Dropdown : public QComboBox
{
public:
    using QComboBox::QComboBox;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QComboBox::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(isEnabled() ? "#a7bbb9" : "#65767a"), 1.5,
                            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const qreal x = width() - 13;
        const qreal y = height() / 2.0;
        painter.drawPolyline(QPolygonF({{x - 3.5, y - 1.8}, {x, y + 1.8}, {x + 3.5, y - 1.8}}));
    }
};
}

class Preview : public QWidget
{
public:
    explicit Preview(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumSize(400, 280);
        setAccessibleName(QCoreApplication::translate("Window", "TURZX theme preview"));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setFrame(const QImage &frame)
    {
        image_ = frame;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto available = rect().adjusted(13, 13, -13, -13);
        const auto size = image_.size().scaled(available.size(), Qt::KeepAspectRatio);
        const QRect target(available.center() - QPoint(size.width() / 2, size.height() / 2), size);
        painter.setPen(QPen(QColor("#35464e"), 1));
        painter.setBrush(QColor("#090e13"));
        painter.drawRoundedRect(QRectF(target.adjusted(-7, -7, 7, 7)), 11, 11);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target, image_);
    }

private:
    QImage image_;
};

Window::Window(const QString &dataDirectory, const QString &language, bool previewOnly, bool demoPreview)
    : themesDirectory_(QDir(dataDirectory).filePath(QStringLiteral("themes"))),
      settings_(std::make_unique<QSettings>(QDir(dataDirectory).filePath(QStringLiteral("settings.ini")),
                                             QSettings::IniFormat)),
      themes_(loadThemes(themesDirectory_)), previewOnly_(previewOnly)
{
    setWindowTitle(tr("TURZX Dashboard"));
    setWindowIcon(displayIcon());
    buildUi(language);
    loadSettings();
    setupTray();

    if (!previewOnly_) {
        auto *display = new TurzxDisplay;
        display->moveToThread(&displayThread_);
        connect(&displayThread_, &QThread::started, display, &TurzxDisplay::start);
        connect(&displayThread_, &QThread::finished, display, &QObject::deleteLater);
        connect(this, &Window::displayConfiguration, display, &TurzxDisplay::configure);
        connect(this, &Window::frameReady, display, &TurzxDisplay::submit);
        connect(this, &Window::clearDisplay, display, &TurzxDisplay::clear);
        connect(this, &Window::resumeDisplay, display, &TurzxDisplay::resume);
        connect(this, &Window::resetDisplay, display, &TurzxDisplay::reset);
        connect(this, &Window::stopDisplay, display, &TurzxDisplay::stop, Qt::BlockingQueuedConnection);
        connect(display, &TurzxDisplay::statusChanged, this, &Window::deviceStatus);
        displayThread_.start();
    }

    if (!demoPreview) {
        auto *sensors = new Sensors;
        sensors->moveToThread(&sensorsThread_);
        connect(&sensorsThread_, &QThread::started, sensors, &Sensors::start);
        connect(&sensorsThread_, &QThread::finished, sensors, &QObject::deleteLater);
        connect(this, &Window::requestSample, sensors, &Sensors::sample);
        connect(sensors, &Sensors::sampled, this, &Window::readSample);
        sensorsThread_.start();
    }

    configureDisplay();
    deviceStatus(previewOnly_ ? tr("Preview mode · USB disabled") : tr("Looking for TURZX…"), false);
    updateImages(true);
    refresh_ = new QTimer(this);
    refresh_->setInterval(qRound(period_->value() * 1000));
    connect(refresh_, &QTimer::timeout, this, [this] {
        if (!samplePending_) {
            samplePending_ = true;
            emit requestSample();
        }
    });
    refresh_->start();
    auto *portTimer = new QTimer(this);
    connect(portTimer, &QTimer::timeout, this, &Window::refreshPorts);
    if (!previewOnly_)
        portTimer->start(3000);
}

Window::~Window()
{
    saveSettings();
    if (displayThread_.isRunning()) {
        emit stopDisplay();
        displayThread_.quit();
        displayThread_.wait();
    }
    sensorsThread_.quit();
    sensorsThread_.wait();
}

void Window::buildUi(const QString &language)
{
    auto *root = new QWidget;
    setCentralWidget(root);
    setStyleSheet(QStringLiteral(R"(
        QMainWindow, QWidget#dashboard { background: #10181d; color: #e8f1ef; }
        QLabel { color: #e8f1ef; }
        QLabel[role="title"] { font-size: 24px; font-weight: 700; }
        QLabel[role="section"] { font-size: 15px; font-weight: 650; }
        QLabel[role="muted"] { color: #a7bbb9; }
        QLabel[role="state"] { color: #a7bbb9; padding: 6px 10px;
            background: #1d2b31; border-radius: 7px; }
        QFrame#card { background: #172229; border: 1px solid #293943; border-radius: 12px; }
        QPushButton, QComboBox, QDoubleSpinBox { background: #21323b; color: #e8f1ef;
            border: 1px solid #384d59; border-radius: 6px; padding: 6px 10px; min-height: 19px; }
        QComboBox { padding-right: 22px; }
        QComboBox::drop-down { width: 18px; border: 0; }
        QComboBox::down-arrow { image: none; }
        QComboBox QAbstractItemView { background: #21323b; color: #e8f1ef;
            selection-background-color: #37565f; selection-color: #ffffff; }
        QPushButton:hover { background: #2b414c; }
        QPushButton:focus, QComboBox:focus, QDoubleSpinBox:focus { border-color: #7de9c4; }
        QPushButton[primary="true"] { background: #7de9c4; color: #132926; border-color: #7de9c4;
            font-weight: 700; }
        QPushButton[primary="true"]:hover { background: #a3f4db; }
        QPushButton:disabled, QComboBox:disabled { background: #1b282e; color: #78868b; border-color: #2c3940; }
        QSlider::groove:horizontal { height: 4px; background: #3b535d; border-radius: 2px; }
        QSlider::handle:horizontal { background: #7de9c4; width: 14px; margin: -5px 0; border-radius: 7px; }
    )"));
    root->setObjectName(QStringLiteral("dashboard"));
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(22, 18, 22, 22);
    layout->setSpacing(14);

    auto *header = new QHBoxLayout;
    auto *title = new QLabel(tr("TURZX Dashboard"));
    title->setProperty("role", "title");
    connectionLabel_ = new QLabel;
    connectionLabel_->setTextFormat(Qt::PlainText);
    connectionLabel_->setProperty("role", "state");
    header->addWidget(title);
    header->addStretch();
    header->addWidget(connectionLabel_);
    layout->addLayout(header);

    auto *columns = new QHBoxLayout;
    columns->setSpacing(14);
    auto *screen = card();
    auto *screenLayout = new QVBoxLayout(screen);
    screenLayout->setContentsMargins(17, 15, 17, 15);
    auto *caption = new QHBoxLayout;
    caption->addWidget(heading(tr("Screen preview")));
    caption->addStretch();
    activeLabel_ = new QLabel;
    activeLabel_->setTextFormat(Qt::PlainText);
    activeLabel_->setProperty("role", "muted");
    caption->addWidget(activeLabel_);
    screenLayout->addLayout(caption);
    preview_ = new Preview;
    screenLayout->addWidget(preview_, 1);
    auto *sensors = new QHBoxLayout;
    sensorLabel_ = new QLabel;
    sensorLabel_->setTextFormat(Qt::PlainText);
    sensorLabel_->setProperty("role", "muted");
    sensors->addWidget(sensorLabel_, 1);
#ifdef Q_OS_WIN
    elevateButton_ = new QPushButton(tr("Enable CPU sensors"));
    sensors->addWidget(elevateButton_);
    elevateButton_->hide();
    connect(elevateButton_, &QPushButton::clicked, this, [this] {
        const auto exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        const auto result = ShellExecuteW(nullptr, L"runas", reinterpret_cast<LPCWSTR>(exe.utf16()),
                                          L"--wait-for-instance", nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) > 32) {
            saveSettings();
            qApp->quit();
        }
    });
#endif
    screenLayout->addLayout(sensors);
    columns->addWidget(screen, 1);

    auto *controls = new QVBoxLayout;
    controls->setSpacing(14);
    auto *theme = card();
    auto *themeLayout = new QVBoxLayout(theme);
    themeLayout->setContentsMargins(15, 14, 15, 15);
    themeLayout->addWidget(heading(tr("Themes")));
    themePicker_ = new Dropdown;
    themePicker_->setAccessibleName(tr("Preview theme"));
    themePicker_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    themePicker_->setMinimumContentsLength(18);
    themeLayout->addWidget(themePicker_);
    description_ = new QLabel;
    description_->setWordWrap(true);
    description_->setTextFormat(Qt::PlainText);
    description_->setProperty("role", "muted");
    description_->setMinimumHeight(28);
    themeLayout->addWidget(description_);
    auto *themeActions = new QHBoxLayout;
    auto *importButton = new QPushButton(tr("Import…"));
    applyButton_ = new QPushButton(tr("Apply theme"));
    applyButton_->setProperty("primary", true);
    themeActions->addWidget(importButton);
    themeActions->addWidget(applyButton_);
    themeLayout->addLayout(themeActions);
    controls->addWidget(theme);

    auto *device = card();
    auto *deviceLayout = new QVBoxLayout(device);
    deviceLayout->setContentsMargins(15, 14, 15, 15);
    deviceLayout->addWidget(heading(tr("Display")));
    auto *settings = new QFormLayout;
    settings->setLabelAlignment(Qt::AlignLeft);
    portPicker_ = new Dropdown;
    portPicker_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    portPicker_->setMinimumContentsLength(9);
    settings->addRow(tr("Port"), portPicker_);
    orientation_ = new Dropdown;
    orientation_->addItem(tr("Landscape"), REVA_LANDSCAPE);
    orientation_->addItem(tr("Landscape reversed"), REVA_REVERSE_LANDSCAPE);
    orientation_->addItem(tr("Portrait · rotated"), REVA_PORTRAIT);
    orientation_->addItem(tr("Portrait reversed · rotated"), REVA_REVERSE_PORTRAIT);
    settings->addRow(tr("Orientation"), orientation_);
    brightness_ = new QSlider(Qt::Horizontal);
    brightness_->setRange(0, REVA_MAX_BRIGHTNESS);
    brightness_->setAccessibleName(tr("Brightness"));
    brightnessLabel_ = new QLabel;
    auto *slider = new QHBoxLayout;
    slider->addWidget(brightness_, 1);
    slider->addWidget(brightnessLabel_);
    settings->addRow(tr("Brightness"), slider);
    period_ = new QDoubleSpinBox;
    period_->setRange(0.25, 10.0);
    period_->setSingleStep(0.25);
    period_->setSuffix(tr(" s"));
    settings->addRow(tr("Refresh"), period_);
    auto *languagePicker = new Dropdown;
    languagePicker->setObjectName(QStringLiteral("interfaceLanguage"));
    languagePicker->addItem(QStringLiteral("English"), QStringLiteral("en"));
    languagePicker->addItem(QStringLiteral("Français"), QStringLiteral("fr"));
    languagePicker->setCurrentIndex(languagePicker->findData(language));
    settings->addRow(tr("Language"), languagePicker);
    gpuPicker_ = new Dropdown;
    gpuPicker_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    gpuPicker_->setMinimumContentsLength(12);
    gpuPicker_->addItem(tr("Automatic"), QString());
    gpuPicker_->setEnabled(false);
    settings->addRow(tr("Graphics card"), gpuPicker_);
    connect(gpuPicker_, &QComboBox::activated, this, [this](int index) {
        gpuKey_ = gpuPicker_->itemData(index).toString();
        applyGpuReading(snapshot_, gpuKey_);
        const auto metrics = history_.keys();
        for (const auto &metric : metrics) {
            if (metric.startsWith(QStringLiteral("gpu_")) || metric.startsWith(QStringLiteral("vram_")))
                history_.remove(metric);
        }
        updateImages();
        saveSettings();
    });
    connect(languagePicker, &QComboBox::activated, this, [this, languagePicker, language](int index) {
        const auto selected = languagePicker->itemData(index).toString();
        if (selected != language)
            emit languageChanged(selected);
    });
    deviceLayout->addLayout(settings);

    powerButton_ = new QPushButton;
    clearButton_ = new QPushButton(tr("Clear && pause"));
    resetButton_ = new QPushButton(tr("Reset"));
    deviceLayout->addWidget(powerButton_);
    auto *deviceActions = new QHBoxLayout;
    deviceActions->addWidget(clearButton_);
    deviceActions->addWidget(resetButton_);
    deviceLayout->addLayout(deviceActions);
    controls->addWidget(device);
    controls->addStretch();

    auto *controlColumn = new QWidget;
    controlColumn->setFixedWidth(302);
    controlColumn->setLayout(controls);
    columns->addWidget(controlColumn);
    layout->addLayout(columns, 1);
    resize(940, 545);

    connect(importButton, &QPushButton::clicked, this, &Window::importFromFile);
    connect(applyButton_, &QPushButton::clicked, this, [this] { activateTheme(themePicker_->currentIndex()); });
    connect(themePicker_, &QComboBox::currentIndexChanged, this, [this] { updateImages(); });
    connect(powerButton_, &QPushButton::clicked, this, [this] { setPower(!powered_); });
    connect(clearButton_, &QPushButton::clicked, this, [this] {
        paused_ = !paused_;
        clearButton_->setText(paused_ ? tr("Resume") : tr("Clear && pause"));
        if (paused_)
            emit clearDisplay();
        else
            emit resumeDisplay();
    });
    connect(resetButton_, &QPushButton::clicked, this, [this] {
        paused_ = false;
        clearButton_->setText(tr("Clear && pause"));
        emit resetDisplay();
    });
    connect(portPicker_, &QComboBox::currentIndexChanged, this, [this] { configureDisplay(); saveSettings(); });
    connect(orientation_, &QComboBox::currentIndexChanged, this, [this] {
        configureDisplay();
        updateImages(true);
        saveSettings();
    });
    connect(brightness_, &QSlider::valueChanged, this, [this] { configureDisplay(); saveSettings(); });
    connect(period_, &QDoubleSpinBox::valueChanged, this, [this](double value) {
        if (refresh_)
            refresh_->setInterval(qRound(value * 1000));
        saveSettings();
    });
}

void Window::loadSettings()
{
    const QSignalBlocker blockPort(portPicker_);
    const QSignalBlocker blockOrientation(orientation_);
    const QSignalBlocker blockBrightness(brightness_);
    const QSignalBlocker blockPeriod(period_);
    powered_ = settings_->value(QStringLiteral("display/powered"), true).toBool();
    gpuKey_ = settings_->value(QStringLiteral("telemetry/gpu")).toString();
    brightness_->setValue(settings_->value(QStringLiteral("display/brightness"), 30).toInt());
    period_->setValue(settings_->value(QStringLiteral("display/refresh"), 1.0).toDouble());
    const auto port = settings_->value(QStringLiteral("display/port")).toString();
    const int orientation = settings_->value(QStringLiteral("display/orientation"), REVA_LANDSCAPE).toInt();
    orientation_->setCurrentIndex(qMax(0, orientation_->findData(orientation)));
    portPicker_->addItem(tr("Automatic"), QString());
    if (!port.isEmpty()) {
        portPicker_->addItem(port, port);
        portPicker_->setCurrentIndex(portPicker_->findData(port));
    }
    if (!previewOnly_)
        refreshPorts();
    portPicker_->setEnabled(!previewOnly_);
    const auto activeId = settings_->value(QStringLiteral("theme/active")).toString();
    for (qsizetype i = 0; i < themes_.size(); ++i) {
        if (themes_.at(i).id == activeId)
            activeTheme_ = int(i);
    }
    populateThemes(activeTheme_);
    const auto geometry = settings_->value(QStringLiteral("window/geometry")).toByteArray();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
}

void Window::saveSettings()
{
    if (previewOnly_ || themes_.isEmpty())
        return;
    settings_->setValue(QStringLiteral("display/powered"), powered_);
    settings_->setValue(QStringLiteral("display/brightness"), brightness_->value());
    settings_->setValue(QStringLiteral("display/refresh"), period_->value());
    settings_->setValue(QStringLiteral("display/port"), portPicker_->currentData());
    settings_->setValue(QStringLiteral("display/orientation"), orientation_->currentData());
    settings_->setValue(QStringLiteral("theme/active"), themes_.at(activeTheme_).id);
    settings_->setValue(QStringLiteral("telemetry/gpu"), gpuKey_);
    settings_->setValue(QStringLiteral("window/geometry"), saveGeometry());
}

void Window::setupTray()
{
    if (previewOnly_ || !QSystemTrayIcon::isSystemTrayAvailable())
        return;
    auto *menu = new QMenu(this);
    menu->addAction(tr("Open dashboard"), this, &Window::openWindow);
    menu->addSeparator();
    powerAction_ = menu->addAction(QString(), this, [this] { setPower(!powered_); });
    auto *levels = menu->addMenu(tr("Brightness"));
    for (const int value : {10, 20, 30, 40, 50}) {
        levels->addAction(tr("%1%").arg(value), this, [this, value] { brightness_->setValue(value); });
    }
    trayThemes_ = menu->addMenu(tr("Themes"));
    populateThemes(activeTheme_);
    menu->addSeparator();
    menu->addAction(tr("Quit"), this, [this] { quitting_ = true; qApp->quit(); });

    tray_ = new QSystemTrayIcon(windowIcon(), this);
    tray_->setContextMenu(menu);
    connect(tray_, &QSystemTrayIcon::activated, this, [this](auto reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            openWindow();
    });
    tray_->show();
}

bool Window::hasTray() const
{
    return tray_ && QSystemTrayIcon::isSystemTrayAvailable();
}

void Window::populateThemes(int selected)
{
    const QSignalBlocker blocker(themePicker_);
    themePicker_->clear();
    if (trayThemes_)
        trayThemes_->clear();
    for (qsizetype i = 0; i < themes_.size(); ++i) {
        const auto &theme = themes_.at(i);
        themePicker_->addItem(theme.name);
        if (trayThemes_) {
            auto *action = trayThemes_->addAction(theme.name, this, [this, i] { activateTheme(int(i)); });
            action->setCheckable(true);
            action->setChecked(i == activeTheme_);
        }
    }
    themePicker_->setCurrentIndex(selected);
}

void Window::activateTheme(int index)
{
    if (index < 0 || index >= themes_.size())
        return;
    activeTheme_ = index;
    const bool wasPaused = paused_;
    paused_ = false;
    clearButton_->setText(tr("Clear && pause"));
    populateThemes(index);
    updateImages(true);
    if (wasPaused)
        emit resumeDisplay();
    saveSettings();
}

void Window::importFromFile()
{
    const auto options = QLocale().language() == QLocale::system().language()
        ? QFileDialog::Options{} : QFileDialog::DontUseNativeDialog;
    const QString file = QFileDialog::getOpenFileName(this, tr("Import a TURZX theme"), QString(),
                                                       tr("Themes and images (*.json *.png)"), nullptr, options);
    if (file.isEmpty())
        return;
    auto result = importTheme(file, themesDirectory_);
    if (!result.error.isEmpty()) {
        QMessageBox::warning(this, tr("Theme import failed"), result.error);
        return;
    }
    themes_.append(std::move(result.theme));
    populateThemes(int(themes_.size()) - 1);
    updateImages();
}

void Window::refreshPorts()
{
    const auto value = portPicker_->currentData().toString();
    const QSignalBlocker blocker(portPicker_);
    portPicker_->clear();
    portPicker_->addItem(tr("Automatic"), QString());
    for (const auto &port : QSerialPortInfo::availablePorts())
        portPicker_->addItem(port.portName(), port.portName());
    if (!value.isEmpty() && portPicker_->findData(value) < 0)
        portPicker_->addItem(tr("%1 · unavailable").arg(value), value);
    portPicker_->setCurrentIndex(qMax(0, portPicker_->findData(value)));
}

void Window::deviceStatus(const QString &text, bool connected)
{
    connected_ = connected;
    connectionLabel_->setText(text);
    connectionLabel_->setMaximumWidth(460);
    connectionLabel_->setToolTip(text);
    if (tray_)
        tray_->setToolTip(tr("TURZX Dashboard\n%1").arg(text));
    configureDisplay();
}

void Window::setPower(bool enabled)
{
    powered_ = enabled;
    if (enabled) {
        paused_ = false;
        clearButton_->setText(tr("Clear && pause"));
    }
    configureDisplay();
    saveSettings();
}

void Window::configureDisplay()
{
    brightnessLabel_->setText(tr("%1%").arg(brightness_->value()));
    const auto powerText = powered_ ? tr("Turn screen off") : tr("Turn screen on");
    powerButton_->setText(powerText);
    powerButton_->setEnabled(!previewOnly_);
    if (powerAction_)
        powerAction_->setText(powerText);
    clearButton_->setEnabled(connected_ && powered_);
    resetButton_->setEnabled(connected_);
    emit displayConfiguration(portPicker_->currentData().toString(), orientation_->currentData().toInt(),
                              brightness_->value(), powered_);
}

void Window::updateImages(bool forceFull)
{
    if (themes_.isEmpty() || themePicker_->currentIndex() < 0)
        return;
    const int selected = themePicker_->currentIndex();
    const auto &candidate = themes_.at(selected);
    const int orientation = orientation_->currentData().toInt();
    const auto frame = renderTheme(candidate, snapshot_, history_, orientation);
    preview_->setFrame(frame);
    description_->setText(candidate.byline);
    const auto activeName = themes_.at(activeTheme_).name;
    activeLabel_->setText(activeTheme_ == selected ? tr("Active · %1").arg(activeName)
                                                   : tr("Preview · %1").arg(candidate.name));
    applyButton_->setEnabled(activeTheme_ != selected);
    if (!previewOnly_ && haveSample_) {
        const auto output = activeTheme_ == selected ? frame
                                                    : renderTheme(themes_.at(activeTheme_), snapshot_, history_, orientation);
        emit frameReady(output, forceFull);
    }
}

void Window::readSample(const Snapshot &snapshot)
{
    samplePending_ = false;
    haveSample_ = true;
    snapshot_ = snapshot;
    applyGpuReading(snapshot_, gpuKey_);
    updateSensorControls();
    QHash<QString, bool> used;
    for (const auto &theme : themes_) {
        for (const auto &widget : theme.widgets) {
            if (widget.type == QStringLiteral("spark"))
                used.insert(widget.metric, true);
        }
    }
    for (auto it = used.cbegin(); it != used.cend(); ++it) {
        const auto value = snapshot_.numbers.constFind(it.key());
        if (value == snapshot_.numbers.cend()) {
            history_.remove(it.key());
            continue;
        }
        auto &samples = history_[it.key()];
        if (samples.size() == 24)
            samples.removeFirst();
        samples.append(value.value());
    }
    updateImages();
}

void Window::updateSensorControls()
{
    const auto &gpus = snapshot_.gpus;
    bool changed = gpuPicker_->count() != gpus.size() + 1;
    for (qsizetype i = 0; !changed && i < gpus.size(); ++i)
        changed = gpuPicker_->itemData(int(i) + 1).toString() != gpus.at(i).key;
    if (changed) {
        const QSignalBlocker blocker(gpuPicker_);
        gpuPicker_->clear();
        gpuPicker_->addItem(tr("Automatic"), QString());
        for (const auto &gpu : gpus)
            gpuPicker_->addItem(gpu.name, gpu.key);
        gpuPicker_->setCurrentIndex(qMax(0, gpuPicker_->findData(gpuKey_)));
        gpuPicker_->setEnabled(!gpus.isEmpty());
    }

    const auto metrics = snapshot_.numbers.constFind(QStringLiteral("cpu_temp"));
    const bool hasTemperature = metrics != snapshot_.numbers.cend();
    const auto diagnostic = snapshot_.text.value(QStringLiteral("cpu_sensor_status"));
    const bool accessDenied = diagnostic == QStringLiteral("access_denied");
    const auto source = snapshot_.text.value(QStringLiteral("cpu_sensor_source"));
    if (hasTemperature) {
        const auto value = tr("CPU temperature: %1 °C").arg(QLocale().toString(metrics.value(), 'f', 1));
        sensorLabel_->setText(value);
        sensorLabel_->setToolTip(source);
    } else {
        sensorLabel_->setText(accessDenied ? tr("CPU temperature · administrator access required")
            : diagnostic == QStringLiteral("driver_unavailable") ? tr("CPU temperature · PawnIO unavailable")
            : tr("CPU temperature unavailable"));
        sensorLabel_->setToolTip(sensorLabel_->text());
    }
#ifdef Q_OS_WIN
    elevateButton_->setVisible(!previewOnly_ && !hasTemperature && accessDenied && !IsUserAnAdmin());
#endif
}

void Window::openWindow()
{
    showNormal();
    raise();
    activateWindow();
}

void Window::closeEvent(QCloseEvent *event)
{
    saveSettings();
    if (!quitting_ && hasTray()) {
        hide();
        event->ignore();
    } else {
        event->accept();
    }
}
