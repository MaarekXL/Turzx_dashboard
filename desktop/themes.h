#pragma once

#include "sensors.h"
#include <QColor>
#include <QImage>
#include <QJsonObject>
#include <QRect>

struct Widget {
    QString type;
    QString metric;
    QString label;
    QString value;
    QString unit;
    QRect bounds;
    QColor color;
    int size = 10;
    int precision = 0;
    double maximum = 100;
};

struct Theme {
    QString id;
    QString name;
    QString byline;
    QString style;
    QColor background;
    QColor accent;
    QColor panel;
    QColor text;
    QImage artwork;
    QList<Widget> widgets;
};

struct ThemeResult {
    Theme theme;
    QString error;
};

struct ThemeDraft {
    Theme theme;
    QJsonObject manifest;
    QByteArray backgroundPng;
    QSize sourceSize;
};

struct ThemeDraftResult {
    ThemeDraft draft;
    QString error;
};

using History = QHash<QString, QList<double>>;

QList<Theme> loadThemes(const QString &themeDirectory);
ThemeResult loadTheme(const QString &manifest);
ThemeDraftResult previewTheme(const QString &filePath);
ThemeResult saveTheme(const ThemeDraft &draft, const QString &themeDirectory);
QImage renderTheme(const Theme &theme, const Snapshot &snapshot, const History &history, int orientation);
