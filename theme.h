#pragma once
#include <QColor>
#include <QIcon>
#include <QPalette>

// Centralizes system-theme detection and the visual language used for controls,
// track probabilities, and initial-age cells.
namespace Theme {
enum class MediaIcon { Previous, Play, Pause, Next, Stop };
enum class Mode { Light, Dark, System };
bool systemIsDark();
bool isDark(Mode mode);
const char *modeName(Mode mode);
QPalette palette(bool dark);
QIcon mediaIcon(MediaIcon icon, bool dark);
QIcon appearanceIcon(Mode mode, bool dark);
QColor trackColor(double relativeLikelihood, bool eligible, bool dark);
QColor playingColor(bool dark);
QColor initialColor(bool dark);
QColor textColor(bool dark);
}
