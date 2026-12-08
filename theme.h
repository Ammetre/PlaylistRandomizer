#pragma once
#include <QColor>
#include <QIcon>
#include <QPalette>

// Centralizes system-theme detection and the visual language used for controls,
// track probabilities, and initial-age cells.
namespace Theme {
enum class MediaIcon { Previous, Play, Pause, Next };
bool systemIsDark();
QPalette palette(bool dark);
QIcon mediaIcon(MediaIcon icon, bool dark);
QColor trackColor(double relativeLikelihood, bool eligible, bool dark);
QColor playingColor(bool dark);
QColor initialColor(bool dark);
QColor textColor(bool dark);
}
