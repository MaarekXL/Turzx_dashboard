#include "themes.h"
#include "reva.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QUuid>

namespace {
constexpr qsizetype maxManifestBytes = 128 * 1024;
constexpr qint64 maxPngBytes = 12 * 1024 * 1024;
const QSize canvasSize(480, 320);

QColor color(const QJsonObject &object, const QString &key, const QColor &fallback)
{
    const QColor result(object.value(key).toString());
    return result.isValid() ? result : fallback;
}

QImage readPng(const QString &path)
{
    if (QFileInfo(path).size() > maxPngBytes)
        return {};
    QImageReader reader(path, "png");
    const auto size = reader.size();
    if (!size.isValid() || size.width() > 4096 || size.height() > 4096)
        return {};
    const auto source = reader.read();
    if (source.isNull() || source.size() == canvasSize)
        return source;
    return source.scaled(canvasSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

QJsonObject readManifest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxManifestBytes)
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

QRect bounds(const QJsonObject &object)
{
    const auto geometry = object.value(QStringLiteral("rect")).toArray();
    if (geometry.size() != 4)
        return {};
    const int x = geometry.at(0).toInt(-1);
    const int y = geometry.at(1).toInt(-1);
    const int width = geometry.at(2).toInt(-1);
    const int height = geometry.at(3).toInt(-1);
    if (x < 0 || y < 0 || width < 1 || height < 1 || x >= canvasSize.width() || y >= canvasSize.height()
        || width > canvasSize.width() - x || height > canvasSize.height() - y)
        return {};
    return QRect(x, y, width, height);
}

QPainterPath clippedPanel(const QRectF &rect, int corner)
{
    const auto l = rect.left();
    const auto t = rect.top();
    const auto r = rect.right();
    const auto b = rect.bottom();
    QPainterPath outline;
    const auto bevel = qMin(qreal(corner), qMin(rect.width(), rect.height()) / 2);
    outline.moveTo(l + bevel, t);
    outline.lineTo(r - bevel, t);
    outline.lineTo(r, t + bevel);
    outline.lineTo(r, b - bevel);
    outline.lineTo(r - bevel, b);
    outline.lineTo(l + bevel, b);
    outline.lineTo(l, b - bevel);
    outline.lineTo(l, t + bevel);
    outline.closeSubpath();
    return outline;
}

void drawBackdrop(QPainter &painter, const Theme &theme)
{
    painter.fillRect(QRect(QPoint(), canvasSize), theme.background);
    if (!theme.artwork.isNull()) {
        painter.drawImage(QPoint((canvasSize.width() - theme.artwork.width()) / 2,
                                 (canvasSize.height() - theme.artwork.height()) / 2), theme.artwork);
        return;
    }

    QColor subtle = theme.accent;
    subtle.setAlpha(32);
    painter.setPen(subtle);
    painter.setBrush(Qt::NoBrush);
    if (theme.style == QStringLiteral("cyber")) {
        for (int x = 0; x < canvasSize.width(); x += 16)
            painter.drawLine(x, 0, x, canvasSize.height());
        for (int y = 0; y < canvasSize.height(); y += 16)
            painter.drawLine(0, y, canvasSize.width(), y);
    } else if (theme.style == QStringLiteral("apollo") || theme.style == QStringLiteral("demon")) {
        const QPoint center(240, theme.style == QStringLiteral("apollo") ? 151 : 132);
        for (int radius : {30, 52, 73, 92})
            painter.drawEllipse(center, radius, radius);
        painter.drawLine(center.x() - 112, center.y(), center.x() + 112, center.y());
        painter.drawLine(center.x(), center.y() - 98, center.x(), center.y() + 98);
        if (theme.style == QStringLiteral("demon")) {
            painter.drawPolygon(QPolygon({center + QPoint(0, -88), center + QPoint(74, 46),
                                          center + QPoint(-74, 46)}));
            painter.drawPolygon(QPolygon({center + QPoint(0, 88), center + QPoint(74, -46),
                                          center + QPoint(-74, -46)}));
        }
    }
}

QString widgetValue(const Widget &widget, const Snapshot &snapshot)
{
    if (widget.metric.isEmpty())
        return widget.value;
    if (const auto value = snapshot.text.constFind(widget.metric); value != snapshot.text.cend()) {
        auto text = value.value();
        if (widget.metric == QStringLiteral("cpu_name")) {
            text.remove(QStringLiteral("(R)"), Qt::CaseInsensitive);
            text.remove(QStringLiteral("(TM)"), Qt::CaseInsensitive);
            text.remove(QRegularExpression(QStringLiteral("\\s+(?:CPU\\s+)?@.*$")));
            text.remove(QRegularExpression(QStringLiteral("\\s+\\d+-Core Processor$")));
            text.remove(QStringLiteral(" Processor"), Qt::CaseInsensitive);
        } else if (widget.metric == QStringLiteral("gpu_name")) {
            text.remove(QStringLiteral("NVIDIA GeForce "), Qt::CaseInsensitive);
            text.remove(QStringLiteral("(R)"), Qt::CaseInsensitive);
            text.remove(QStringLiteral("(TM)"), Qt::CaseInsensitive);
        }
        return text.simplified();
    }
    if (const auto value = snapshot.numbers.constFind(widget.metric); value != snapshot.numbers.cend())
        return QString::number(value.value(), 'f', widget.precision) + widget.unit;
    return QStringLiteral("—");
}

void drawWidget(QPainter &painter, const Theme &theme, const Widget &widget,
                const Snapshot &snapshot, const History &history)
{
    painter.save();
    painter.setClipRect(widget.bounds.adjusted(0, 0, 1, 1));
    const QColor ink = widget.color.isValid() ? widget.color : theme.accent;
    painter.setPen(ink);
    const QString &type = widget.type;
    const QRect &box = widget.bounds;
    if (type == QStringLiteral("panel")) {
        QColor outline = ink;
        outline.setAlpha(145);
        painter.setPen(outline);
        QColor fill = theme.panel;
        fill.setAlpha(226);
        painter.setBrush(fill);
        painter.drawPath(clippedPanel(QRectF(box.adjusted(0, 0, -1, -1)), 6));
    } else if (type == QStringLiteral("bar")) {
        const double value = snapshot.numbers.value(widget.metric, 0.0);
        const auto percent = qBound(0.0, value / widget.maximum, 1.0);
        const int count = qBound(1, box.width() / 8, 24);
        for (int i = 0; i < count; ++i) {
            const int left = box.left() + i * box.width() / count;
            const int width = qMax(1, box.left() + (i + 1) * box.width() / count - left - 1);
            QColor segment = ink;
            segment.setAlpha(i < qRound(percent * count) ? 255 : 48);
            painter.fillRect(QRect(left, box.top(), width, box.height()), segment);
        }
    } else if (type == QStringLiteral("spark")) {
        const auto samples = history.value(widget.metric);
        QPainterPath trace;
        for (qsizetype i = 0; i < samples.size(); ++i) {
            const auto x = box.left() + (i + 24 - samples.size()) * (box.width() - 1) / 23.0;
            const auto y = box.bottom() - qBound(0.0, samples.at(i) / widget.maximum, 1.0) * (box.height() - 1);
            if (i == 0)
                trace.moveTo(x, y);
            else
                trace.lineTo(x, y);
        }
        painter.drawPath(trace);
    } else {
        QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        font.setPixelSize(widget.size);
        font.setBold(widget.size >= 15);
        painter.setFont(font);
        painter.setPen(widget.color.isValid() ? widget.color : theme.text);
        const QString content = widget.label + widgetValue(widget, snapshot);
        const QString displayText = painter.fontMetrics().elidedText(content, Qt::ElideRight, box.width());
        painter.drawText(box, Qt::AlignVCenter | Qt::AlignLeft, displayText);
    }
    painter.restore();
}
}

ThemeResult loadTheme(const QString &manifest)
{
    const auto object = readManifest(manifest);
    const auto name = object.value(QStringLiteral("name")).toString().trimmed();
    if (object.value(QStringLiteral("version")).toInt() != 1 || name.isEmpty() || name.size() > 80)
        return {{}, QCoreApplication::translate("Theme", "Expected a version 1 theme and a name of up to 80 characters.")};
    Theme theme;
    theme.id = QFileInfo(manifest).completeBaseName();
    theme.name = name;
    theme.byline = object.value(QStringLiteral("description")).toString().left(160);
    if (QLocale().language() == QLocale::French) {
        const auto description = object.value(QStringLiteral("descriptionFr")).toString().left(160);
        if (!description.isEmpty())
            theme.byline = description;
    }
    theme.style = object.value(QStringLiteral("style")).toString();
    theme.background = color(object, QStringLiteral("backgroundColor"), QColor("#091012"));
    theme.panel = color(object, QStringLiteral("panelColor"), QColor("#121b1e"));
    theme.accent = color(object, QStringLiteral("accent"), QColor("#56e7bc"));
    theme.text = color(object, QStringLiteral("textColor"), QColor("#e6ebe7"));

    const auto background = object.value(QStringLiteral("background")).toString();
    if (!background.isEmpty()) {
        if (QFileInfo(background).fileName() != background || background.contains(QLatin1Char('\\'))
            || !background.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
            return {{}, QCoreApplication::translate("Theme", "The background must be a PNG beside the theme file.")};
        const QFileInfo file(QFileInfo(manifest).dir().filePath(background));
        if (file.isSymLink() || (theme.artwork = readPng(file.filePath())).isNull())
            return {{}, QCoreApplication::translate("Theme", "The theme background could not be read as a supported PNG.")};
    }

    const auto widgets = object.value(QStringLiteral("widgets")).toArray();
    if (widgets.size() > 160 || (widgets.isEmpty() && theme.artwork.isNull()))
        return {{}, QCoreApplication::translate("Theme", "Provide a background or between 1 and 160 widgets.")};
    for (const auto &value : widgets) {
        const auto data = value.toObject();
        Widget widget;
        widget.type = data.value(QStringLiteral("type")).toString();
        widget.bounds = bounds(data);
        if (!widget.bounds.isValid()
            || (widget.type != QStringLiteral("panel") && widget.type != QStringLiteral("text")
                && widget.type != QStringLiteral("bar") && widget.type != QStringLiteral("spark")))
            return {{}, QCoreApplication::translate("Theme", "A widget has an unknown type or lies outside the 480 × 320 canvas.")};
        widget.metric = data.value(QStringLiteral("metric")).toString().left(64);
        widget.label = data.value(QStringLiteral("label")).toString().left(160);
        widget.value = data.value(QStringLiteral("value")).toString().left(160);
        widget.unit = data.value(QStringLiteral("unit")).toString().left(16);
        widget.size = qBound(6, data.value(QStringLiteral("size")).toInt(10), 80);
        widget.precision = qBound(0, data.value(QStringLiteral("precision")).toInt(), 3);
        widget.maximum = qMax(0.01, data.value(QStringLiteral("max")).toDouble(100));
        widget.color = color(data, QStringLiteral("color"), {});
        theme.widgets.append(widget);
    }
    return {theme, {}};
}

QList<Theme> loadThemes(const QString &themeDirectory)
{
    QList<Theme> themes;
    for (const auto &name : {QStringLiteral("cyber"), QStringLiteral("apollo"), QStringLiteral("demon")}) {
        auto result = loadTheme(QStringLiteral(":/") + name + QStringLiteral(".json"));
        if (result.error.isEmpty())
            themes.append(std::move(result.theme));
    }
    QDir directory(themeDirectory);
    for (const auto &subdir : directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        auto result = loadTheme(directory.filePath(subdir + QStringLiteral("/theme.json")));
        if (result.error.isEmpty()) {
            result.theme.id = subdir;
            themes.append(std::move(result.theme));
        }
    }
    return themes;
}

ThemeResult importTheme(const QString &filePath, const QString &themeDirectory)
{
    QJsonObject manifest;
    const QFileInfo source(filePath);
    QString imagePath;
    if (source.suffix().compare(QStringLiteral("png"), Qt::CaseInsensitive) == 0) {
        if (readPng(filePath).isNull())
            return {{}, QCoreApplication::translate("Theme", "The selected file is not a supported PNG.")};
        manifest = {{QStringLiteral("version"), 1}, {QStringLiteral("name"), source.completeBaseName().left(80)}};
        imagePath = filePath;
    } else {
        const auto parsed = loadTheme(filePath);
        if (!parsed.error.isEmpty())
            return parsed;
        manifest = readManifest(filePath);
        const auto name = manifest.value(QStringLiteral("background")).toString();
        if (!name.isEmpty())
            imagePath = source.dir().filePath(name);
    }

    if (!QDir().mkpath(themeDirectory))
        return {{}, QCoreApplication::translate("Theme", "Could not create the themes directory.")};
    QDir directory(themeDirectory);
    QTemporaryDir stage(directory.filePath(QStringLiteral(".import-XXXXXX")));
    if (!stage.isValid())
        return {{}, QCoreApplication::translate("Theme", "Could not start the theme import.")};
    if (!imagePath.isEmpty()) {
        if (!QFile::copy(imagePath, stage.filePath(QStringLiteral("background.png"))))
            return {{}, QCoreApplication::translate("Theme", "Could not copy the theme background.")};
        manifest.insert(QStringLiteral("background"), QStringLiteral("background.png"));
    }
    const auto manifestPath = stage.filePath(QStringLiteral("theme.json"));
    QFile destination(manifestPath);
    const auto json = QJsonDocument(manifest).toJson();
    if (!destination.open(QIODevice::WriteOnly) || destination.write(json) != json.size() || !destination.flush())
        return {{}, QCoreApplication::translate("Theme", "Could not write the theme manifest.")};
    destination.close();
    auto result = loadTheme(manifestPath);
    if (!result.error.isEmpty())
        return result;
    result.theme.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!directory.rename(stage.path(), directory.filePath(result.theme.id)))
        return {{}, QCoreApplication::translate("Theme", "Could not finish saving the imported theme.")};
    return result;
}

QImage renderTheme(const Theme &theme, const Snapshot &snapshot, const History &history, int orientation)
{
    QImage frame(canvasSize, QImage::Format_RGB32);
    frame.fill(theme.background);
    QPainter painter(&frame);
    painter.setRenderHint(QPainter::Antialiasing);
    drawBackdrop(painter, theme);
    for (const auto &widget : theme.widgets)
        drawWidget(painter, theme, widget, snapshot, history);
    painter.end();
    if (orientation < REVA_LANDSCAPE)
        frame = frame.transformed(QTransform().rotate(90), Qt::FastTransformation);
    return frame;
}
