#pragma once
#include "scheduler.h"
#include "theme.h"
#include <QMainWindow>
#include <vlc/vlc.h>
#include <unordered_map>

// Window owns the Qt controls and libVLC player instance. Scheduler is the
// source of truth for track selection and history; this class coordinates UI,
// transport actions, and calls into libVLC.
class PlaylistTable;
class QLabel;
class QPushButton;
class QSlider;
class QRadioButton;
class QTimer;

class PlayerWindow : public QMainWindow {
    Scheduler scheduler;
    fs::path playlistPath;
    // These pointers represent VLC-owned objects; media is released immediately
    // after set_media(), while vlc and player follow this window's lifetime.
    libvlc_instance_t *vlc = nullptr;
    libvlc_media_player_t *player = nullptr;
    PlaylistTable *songsList = nullptr;
    QLabel *nowPlaying = nullptr;
    QLabel *status = nullptr;
    QLabel *legend = nullptr;
    QPushButton *nextButton = nullptr;
    QSlider *themeSlider = nullptr;
    bool darkTheme = false;
    Theme::Mode themeMode = Theme::Mode::System;
    bool uiReady = false;
    void applyTheme();
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    QPushButton *pauseButton = nullptr;
    QPushButton *previousButton = nullptr;
    QPushButton *stopAfterButton = nullptr;
    QSlider *seekSlider = nullptr;
    QSlider *volumeSlider = nullptr;
    QPushButton *timeToggleButton = nullptr;
    QLabel *durationLabel = nullptr;
    bool showRemainingTime = false;
    std::string previousPath;
    QRadioButton *shuffleButton = nullptr;
    QTimer *pollTimer = nullptr;
    QTimer *durationTimer = nullptr;
    std::unordered_map<std::string, libvlc_time_t> trackLengths;
    std::unordered_map<std::string, libvlc_media_t *> pendingTrackLengths;
    std::string currentPath;
    bool closing = false;
    bool finishedBeforeClose = false;
    bool hasStarted = false;
    bool isPaused = false;
    // Suppress spurious Ended events from the previous media during next().
    bool startNext();

    bool startOrResume();

    void stopPlayback();

    void pollPlayback();

    // Transport-only playback: no scheduler.next(), history writes, or clock changes.
    void playPrevious();

    bool playPath(const std::string &path);

    static QString formatTime(libvlc_time_t milliseconds);

    void updateTimeLabels(libvlc_time_t elapsed, libvlc_time_t duration);

    void updateTransport();

    void updateStatus();

    void refreshList();

    void updateTrackLengths();

    fs::path historyPath() const;

    void saveHistory();

    void closeEvent(QCloseEvent *event) override;

    void save();

    void addFiles();

    void removeSelected();

    void updatePlayPauseButton();

    void togglePause();

public:
    PlayerWindow(fs::path playlist, std::vector<std::string> tracks, QWidget *parent = nullptr,
                 const std::vector<const char *> &vlcArguments = {},
                 ShuffleWeight weight = ShuffleWeight::ThreeHalves, bool startInShuffle = false);

    ~PlayerWindow() override;
};
