#pragma once

#include "sensors.h"
#include <QColor>
#include <QImage>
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

using History = QHash<QString, QList<double>>;

QList<Theme> loadThemes(const QString &themeDirectory);
ThemeResult loadTheme(const QString &manifest);
ThemeResult importTheme(const QString &filePath, const QString &themeDirectory);
QImage renderTheme(const Theme &theme, const Snapshot &snapshot, const History &history, int orientation);
