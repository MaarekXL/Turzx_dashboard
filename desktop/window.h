#pragma once

#include "themes.h"
#include <QMainWindow>
#include <QThread>
#include <memory>
#include <optional>

class QAction;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QMenu;
class QPushButton;
class QSettings;
class QSlider;
class QSpinBox;
class QSystemTrayIcon;
class QTabWidget;
class QTimer;
class Preview;

class Window : public QMainWindow
{
    Q_OBJECT
public:
    Window(const QString &dataDirectory, const QString &language, bool previewOnly, bool demoPreview = false);
    ~Window() override;
    bool hasTray() const;

signals:
    void displayConfiguration(const QString &port, int orientation, int brightness, bool powered);
    void frameReady(const QImage &frame, bool forceFull);
    void clearDisplay();
    void resumeDisplay();
    void resetDisplay();
    void requestSample();
    void stopDisplay();
    void languageChanged(const QString &language);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void buildUi(const QString &language);
    QWidget *buildHelpPage();
    void setupTray();
    void loadSettings();
    void saveSettings();
    void activateTheme(int index);
    void choosePreviewFile();
    void previewFile(const QString &filePath);
    void savePreview();
    void dismissPreview();
    void populateThemes(int selected);
    void refreshPorts();
    void deviceStatus(const QString &text, bool connected);
    void setPower(bool enabled);
    void configureDisplay();
    void updateImages(bool forceFull = false);
    void readSample(const Snapshot &snapshot);
    void updateSensorControls();
    void openWindow();

    QString themesDirectory_;
    std::unique_ptr<QSettings> settings_;
    QList<Theme> themes_;
    std::optional<ThemeDraft> draft_;
    Snapshot snapshot_ = Sensors::demo();
    History history_;
    QThread displayThread_;
    QThread sensorsThread_;
    QTimer *refresh_ = nullptr;
    QTabWidget *tabs_ = nullptr;
    QComboBox *themePicker_ = nullptr;
    QComboBox *portPicker_ = nullptr;
    QComboBox *orientation_ = nullptr;
    QComboBox *gpuPicker_ = nullptr;
    QLabel *description_ = nullptr;
    QLabel *activeLabel_ = nullptr;
    QLabel *validationLabel_ = nullptr;
    QLabel *connectionLabel_ = nullptr;
    QLabel *sensorLabel_ = nullptr;
    Preview *preview_ = nullptr;
    QPushButton *applyButton_ = nullptr;
    QPushButton *powerButton_ = nullptr;
    QPushButton *clearButton_ = nullptr;
    QPushButton *resetButton_ = nullptr;
    QPushButton *elevateButton_ = nullptr;
    QWidget *draftControls_ = nullptr;
    QCheckBox *demoPreview_ = nullptr;
    QSlider *brightness_ = nullptr;
    QSpinBox *brightnessValue_ = nullptr;
    QDoubleSpinBox *period_ = nullptr;
    QSystemTrayIcon *tray_ = nullptr;
    QAction *powerAction_ = nullptr;
    QMenu *trayThemes_ = nullptr;
    int activeTheme_ = 0;
    QString gpuKey_;
    bool previewOnly_;
    bool connected_ = false;
    bool powered_ = true;
    bool paused_ = false;
    bool quitting_ = false;
    bool samplePending_ = false;
    bool haveSample_ = false;
};
