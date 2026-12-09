#include "theme.h"
#include <QApplication>
#include <QPainter>
#include <QStyleHints>
#include <QPolygonF>
#include <QPainterPath>
#include <algorithm>

// Converts platform/theme colors into one shared dark/light representation.
bool Theme::systemIsDark() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const auto scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) return scheme == Qt::ColorScheme::Dark;
#endif
    // Qt 5 / older Qt 6: follow the palette supplied by the platform theme.
    return QApplication::palette().color(QPalette::Window).lightness() < 128;
}

bool Theme::isDark(Mode mode) {
    return mode == Mode::Dark || (mode == Mode::System && systemIsDark());
}

const char *Theme::modeName(Mode mode) {
    switch (mode) {
    case Mode::Light: return "Light";
    case Mode::Dark: return "Dark";
    case Mode::System: return "System";
    }
    return "System";
}

QPalette Theme::palette(bool dark) {
    QPalette result = QApplication::palette();
    result.setColor(QPalette::Window, QColor(dark ? "#202124" : "#f4f4f4"));
    result.setColor(QPalette::WindowText, textColor(dark));
    result.setColor(QPalette::Base, QColor(dark ? "#18191b" : "#ffffff"));
    result.setColor(QPalette::AlternateBase, QColor(dark ? "#292b2e" : "#eeeeee"));
    result.setColor(QPalette::Text, textColor(dark));
    result.setColor(QPalette::Button, QColor(dark ? "#34363a" : "#e8e8e8"));
    result.setColor(QPalette::ButtonText, textColor(dark));
    result.setColor(QPalette::ToolTipBase, QColor(dark ? "#34363a" : "#ffffe1"));
    result.setColor(QPalette::ToolTipText, textColor(dark));
    result.setColor(QPalette::Highlight, QColor(dark ? "#466a96" : "#bdd8fb"));
    result.setColor(QPalette::HighlightedText, textColor(dark));
    result.setColor(QPalette::Light, QColor(dark ? "#55585e" : "#ffffff"));
    result.setColor(QPalette::Mid, QColor(dark ? "#45474c" : "#b0b0b0"));
    result.setColor(QPalette::Dark, QColor(dark ? "#121315" : "#808080"));
    result.setColor(QPalette::Disabled, QPalette::Text, QColor(dark ? "#9b9da2" : "#777777"));
    result.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(dark ? "#9b9da2" : "#777777"));
    result.setColor(QPalette::Disabled, QPalette::WindowText, QColor(dark ? "#9b9da2" : "#777777"));
    return result;
}

QIcon Theme::mediaIcon(MediaIcon icon, bool dark) {
    QIcon result;
    for (int size : {24, 48, 96}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(size / 24.0, size / 24.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(dark ? Qt::white : Qt::black);
        switch (icon) {
        case MediaIcon::Play:
            painter.drawPolygon(QPolygonF{QPointF(7, 4), QPointF(20, 12), QPointF(7, 20)});
            break;
        case MediaIcon::Pause:
            painter.drawRect(QRectF(6, 4, 4, 16));
            painter.drawRect(QRectF(14, 4, 4, 16));
            break;
        case MediaIcon::Previous:
            painter.drawRect(QRectF(4, 5, 3, 14));
            painter.drawPolygon(QPolygonF{QPointF(19, 4), QPointF(7, 12), QPointF(19, 20)});
            break;
        case MediaIcon::Next:
            painter.drawRect(QRectF(17, 5, 3, 14));
            painter.drawPolygon(QPolygonF{QPointF(5, 4), QPointF(17, 12), QPointF(5, 20)});
            break;
        case MediaIcon::Stop:
            painter.setBrush(QColor("#e53935"));
            painter.drawRect(QRectF(6, 6, 12, 12));
            break;
        }
        painter.end();
        for (auto mode : {QIcon::Normal, QIcon::Disabled, QIcon::Active, QIcon::Selected})
            result.addPixmap(pixmap, mode);
    }
    return result;
}

QIcon Theme::appearanceIcon(Mode mode, bool dark) {
    QIcon result;
    for (int size : {16, 32, 64}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(size / 24.0, size / 24.0);
        const QColor foreground = dark ? Qt::white : QColor("#202020");
        painter.setPen(QPen(foreground, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        if (mode == Mode::Light) {
            painter.drawEllipse(QRectF(8, 8, 8, 8));
            for (int angle = 0; angle < 360; angle += 45) {
                painter.save();
                painter.translate(12, 12);
                painter.rotate(angle);
                painter.drawLine(QPointF(0, -7), QPointF(0, -10));
                painter.restore();
            }
        } else if (mode == Mode::Dark) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(foreground);
            painter.drawEllipse(QRectF(5, 4, 15, 16));
            painter.setCompositionMode(QPainter::CompositionMode_Clear);
            painter.drawEllipse(QRectF(11, 1, 13, 15));
        } else {
            painter.drawRoundedRect(QRectF(3, 4, 18, 13), 1.5, 1.5);
            painter.drawLine(QPointF(12, 17), QPointF(12, 20));
            painter.drawLine(QPointF(8, 21), QPointF(16, 21));
        }
        painter.end();
        result.addPixmap(pixmap);
    }
    return result;
}

QColor Theme::trackColor(double relativeLikelihood, bool eligible, bool dark) {
    if (!eligible) return QColor(dark ? "#713c40" : "#f5a3a3");
    const QColor yellow(dark ? "#716021" : "#ffe280");
    const QColor green(dark ? "#285c3e" : "#82c896");
    const double t = std::clamp(relativeLikelihood, 0.0, 1.0);
    return QColor::fromRgbF(yellow.redF() + t * (green.redF() - yellow.redF()),
                           yellow.greenF() + t * (green.greenF() - yellow.greenF()),
                           yellow.blueF() + t * (green.blueF() - yellow.blueF()));
}

QColor Theme::playingColor(bool dark) { return QColor(dark ? "#2f69a8" : "#b9d6f5"); }
QColor Theme::initialColor(bool dark) { return QColor(dark ? "#44474d" : "#d1d5db"); }
QColor Theme::textColor(bool dark) { return QColor(dark ? "#ffffff" : "#202020"); }
