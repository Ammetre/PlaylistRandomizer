#include "player_window.h"
#include "playlist.h"
#include "theme.h"
#include <QStyleHints>
#include <QEvent>
#include "playlist_table.h"
#include <QApplication>
#include <QSettings>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QColor>
#include <QFontMetrics>
#include <QSlider>
#include <QStyle>
#include <QHeaderView>
#include <QCloseEvent>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QPainter>
#include <QMouseEvent>
#include <QStyleOptionSlider>
#include <algorithm>
#include <stdexcept>

namespace {
class ThemeSlider final : public QSlider {
public:
    explicit ThemeSlider(QWidget *parent) : QSlider(Qt::Horizontal, parent) {}

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            QStyleOptionSlider option;
            initStyleOption(&option);
            const QRect currentHandle = style()->subControlRect(QStyle::CC_Slider, &option,
                QStyle::SC_SliderHandle, this);
            if (!currentHandle.contains(event->pos())) {
                int target = minimum();
                int nearestDistance = std::numeric_limits<int>::max();
                for (int candidate = minimum(); candidate <= maximum(); ++candidate) {
                    QStyleOptionSlider candidateOption = option;
                    candidateOption.sliderPosition = candidate;
                    candidateOption.sliderValue = candidate;
                    const QPoint center = style()->subControlRect(QStyle::CC_Slider, &candidateOption,
                        QStyle::SC_SliderHandle, this).center();
                    const int distance = (event->pos() - center).manhattanLength();
                    if (distance < nearestDistance) {
                        target = candidate;
                        nearestDistance = distance;
                    }
                }
                setValue(target);
                event->accept();
                return;
            }
        }
        QSlider::mousePressEvent(event);
    }

    void paintEvent(QPaintEvent *event) override {
        QSlider::paintEvent(event);
        QStyleOptionSlider option;
        initStyleOption(&option);
        const bool dark = palette().color(QPalette::Window).lightness() < 128;
        QPainter painter(this);
        const QColor modeColors[] = {QColor("#e8a82e"), QColor("#859cff"), QColor("#38b58d")};
        for (int value = 0; value < 3; ++value) {
            QStyleOptionSlider modeOption = option;
            modeOption.sliderPosition = value;
            modeOption.sliderValue = value;
            const QRect modeHandle = style()->subControlRect(QStyle::CC_Slider, &modeOption,
                QStyle::SC_SliderHandle, this);
            const QPoint center = modeHandle.center();
            QColor color = value == this->value()
                ? modeColors[value] : palette().color(QPalette::Mid);
            if (value != this->value()) color.setAlpha(190);
            const auto icon = Theme::appearanceIcon(static_cast<Theme::Mode>(value), dark);
            const qreal deviceRatio = devicePixelRatioF();
            const QPixmap source = icon.pixmap(QSize(24, 24), deviceRatio);
            QPixmap tinted(source.size());
            tinted.setDevicePixelRatio(deviceRatio);
            tinted.fill(Qt::transparent);
            QPainter tintPainter(&tinted);
            tintPainter.drawPixmap(QPointF(0, 0), source);
            tintPainter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tintPainter.fillRect(QRectF(0, 0, 24, 24), color);
            tintPainter.end();
            painter.drawPixmap(QPointF(center.x() - 12, center.y() - 12), tinted);
        }
    }
};

QSettings appearanceSettings() {
    return QSettings(QSettings::IniFormat, QSettings::UserScope,
                     "VLC Music Shuffler", "Playlist Randomizer");
}
}

// Qt and libVLC coordination: Scheduler advances only after a track is selected,
// while this file decides when the media player may start or stop playback.
bool PlayerWindow::startNext() {
    if (scheduler.size() == 0) {
        libvlc_media_player_stop(player);
        hasStarted = false;
        currentPath.clear();
        previousPath.clear();
        previousButton->setEnabled(false);
        updateTransport();
        nowPlaying->setText("Nothing playing — add some files");
        updatePlayPauseButton();
        return false;
    }
    std::size_t i;
    try { i = scheduler.next(); }
    catch (const std::exception &e) {
        QMessageBox::critical(this, "Scheduler error", e.what());
        return false;
    }
    scheduler.setStoppedTrack("");
    refreshList();
    saveHistory();
    const std::string oldPath = currentPath;
    if (!playPath(scheduler.at(i).path)) return false;
    previousPath = oldPath;
    previousButton->setEnabled(!previousPath.empty());
    return true;
}

bool PlayerWindow::startOrResume() {
    const std::string path = scheduler.stoppedTrack();
    if (path.empty()) return startNext();
    if (!playPath(path)) return false;
    scheduler.setStoppedTrack("");
    saveHistory();
    return true;
}

void PlayerWindow::stopPlayback() {
    close(); // Share stop/save behavior with the title-bar close button.
}

// Polled because VLC reporting Ended is the reliable point at which to decide
// whether to advance naturally or close for the Stop-after-this option.
void PlayerWindow::pollPlayback() {
    updateTransport();
    if (!hasStarted || isPaused || libvlc_media_player_get_state(player) != libvlc_Ended) return;
    if (stopAfterButton->isChecked()) {
        finishedBeforeClose = true;
        hasStarted = false;
        pollTimer->stop();
        close();
    } else {
        startNext();
    }
}

void PlayerWindow::playPrevious() {
    if (previousPath.empty()) return;
    const std::string oldPath = currentPath;
    if (playPath(previousPath)) {
        previousPath = oldPath;
        if (!scheduler.stoppedTrack().empty()) {
            scheduler.setStoppedTrack("");
            saveHistory();
        }
    }
    previousButton->setEnabled(!previousPath.empty());
}

// Creates and starts libVLC media for one path. Playback state is separate
// from Scheduler state: a Previous preview can play without advancing history.
bool PlayerWindow::playPath(const std::string &path) {
    libvlc_media_t *media = libvlc_media_new_path(vlc, path.c_str());
    if (!media) {
        QMessageBox::warning(this, "VLC error", "Unable to create media for:\n" + QString::fromStdString(path));
        return false;
    }
    pollTimer->stop();
    libvlc_media_player_stop(player);
    libvlc_media_player_set_media(player, media);
    seekSlider->setValue(0);
    seekSlider->setEnabled(false);
    updateTimeLabels(0, 0);
    libvlc_media_release(media);
    libvlc_audio_set_volume(player, volumeSlider->value());
    int code = libvlc_media_player_play(player);
    pollTimer->start(250);
    hasStarted = (code == 0);
    isPaused = false;
    updatePlayPauseButton();
    if (!hasStarted) {
        QMessageBox::warning(this, "VLC error", "Cannot play:\n" + QString::fromStdString(path));
        return false;
    }
    currentPath = path;
    stopAfterButton->setChecked(false);
    refreshList();
    nowPlaying->setText("Playing: " + QFileInfo(QString::fromStdString(path)).fileName());
    updateStatus();
    return true;
}

QString PlayerWindow::formatTime(libvlc_time_t milliseconds) {
    const auto seconds = std::max<libvlc_time_t>(0, milliseconds) / 1000;
    return QString("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
}

void PlayerWindow::updateTimeLabels(libvlc_time_t elapsed, libvlc_time_t duration) {
    const auto clampedElapsed = std::clamp<libvlc_time_t>(elapsed, 0, std::max<libvlc_time_t>(duration, 0));
    const auto displayedTime = showRemainingTime
        ? std::max<libvlc_time_t>(duration - clampedElapsed, 0) : clampedElapsed;
    timeToggleButton->setText((showRemainingTime ? "-" : "") + formatTime(displayedTime));
    durationLabel->setText(formatTime(duration));
    timeToggleButton->setToolTip(showRemainingTime ? "Show elapsed time" : "Show remaining time");
    timeToggleButton->setAccessibleDescription(showRemainingTime
        ? "Remaining playback time; click to show elapsed time"
        : "Elapsed playback time; click to show remaining time");
}

void PlayerWindow::updateTransport() {
    const auto duration = hasStarted ? libvlc_media_player_get_length(player) : 0;
    const auto elapsed = hasStarted ? libvlc_media_player_get_time(player) : 0;
    seekSlider->setEnabled(hasStarted && duration > 0 && libvlc_media_player_is_seekable(player));
    if (!seekSlider->isSliderDown()) {
        seekSlider->setValue(duration > 0 ? static_cast<int>(
            std::clamp(static_cast<double>(elapsed) / duration, 0.0, 1.0) * 10000) : 0);
    }
    updateTimeLabels(elapsed, duration);
}

void PlayerWindow::updateTrackLengths() {
    bool changed = false;
    for (std::size_t i = 0; i < scheduler.size(); ++i) {
        const std::string &path = scheduler.at(i).path;
        if (trackLengths.count(path)) continue;
        auto pending = pendingTrackLengths.find(path);
        libvlc_media_t *media;
        if (pending == pendingTrackLengths.end()) {
            media = libvlc_media_new_path(vlc, path.c_str());
            if (!media) continue;
            pendingTrackLengths[path] = media;
            libvlc_media_parse_with_options(media, libvlc_media_parse_local, 1500);
        } else {
            media = pending->second;
        }
        const libvlc_time_t duration = libvlc_media_get_duration(media);
        const auto status = libvlc_media_get_parsed_status(media);
        if (duration > 0) {
            trackLengths[path] = duration;
            libvlc_media_release(media);
            pendingTrackLengths.erase(path);
            changed = true;
        } else if (status == libvlc_media_parsed_status_failed
                   || status == libvlc_media_parsed_status_timeout
                   || status == libvlc_media_parsed_status_skipped) {
            libvlc_media_release(media);
            pendingTrackLengths.erase(path);
        }
    }
    if (changed) refreshList();
}

void PlayerWindow::updateStatus() {
    status->setText(QString("%1 tracks | %2%3 | %4 | Playback clock: %5")
        .arg(static_cast<qulonglong>(scheduler.size()))
        .arg(scheduler.isShuffling()
            ? (scheduler.weight() == ShuffleWeight::ThreeHalves ? "Shuffle (age^1.5)" : "Shuffle (age^2)")
            : "Loop")
        .arg(scheduler.size() < 5 && scheduler.isShuffling() ? " (sequential until 5 tracks)" : "")
        .arg(QString::fromStdString(playlistPath.string()))
        .arg(static_cast<qlonglong>(scheduler.playbackClock())));
}

void PlayerWindow::refreshList() {
    const auto chances = scheduler.nextChances();
    const double maximum = chances.empty() ? 0.0 : *std::max_element(chances.begin(), chances.end());
    std::vector<bool> forcedTracks(scheduler.size(), false);
    if (scheduler.isShuffling() && scheduler.size() >= 5) {
        const i64 forcedAge = 2 * static_cast<i64>(scheduler.size()) + 1;
        for (std::size_t i = 0; i < scheduler.size(); ++i) {
            forcedTracks[i] = scheduler.playbackClock() - scheduler.at(i).last >= forcedAge;
        }
    }
    songsList->setRowCount(static_cast<int>(scheduler.size()));
    for (std::size_t i = 0; i < scheduler.size(); ++i) {
        const Song &song = scheduler.at(i);
        const QString path = QString::fromStdString(song.path);
        auto *item = new QTableWidgetItem(QFileInfo(path).fileName());
        const double relative = maximum > 0 ? chances[i] / maximum : 0;
        const QColor color = Theme::trackColor(relative, chances[i] > 0, darkTheme);
        const QString likelihood = QString("Next-track chance: %1% (%2)")
            .arg(chances[i] * 100, 0, 'f', 2)
            .arg(!scheduler.isShuffling() || scheduler.size() < 5 ? "sequential order"
                : (scheduler.weight() == ShuffleWeight::ThreeHalves ? "shuffle, age^1.5" : "shuffle, age^2"));
        item->setData(Qt::UserRole, path);
        item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
        item->setToolTip(path + "\n" + likelihood);
        if (song.path == currentPath) {
            item->setBackground(Theme::playingColor(darkTheme));
            item->setForeground(darkTheme ? Qt::white : QColor("#102a43"));
        } else {
            item->setBackground(color);
            item->setForeground(Theme::textColor(darkTheme));
        }
        songsList->setItem(static_cast<int>(i), 0, item);
        for (int column = 1; column <= 2; ++column) {
            const i64 timestamp = column == 1 ? song.last : song.second;
            const i64 age = scheduler.playbackClock() - timestamp;
            auto *value = new QTableWidgetItem(QString::number(static_cast<qlonglong>(age)));
            value->setFlags(value->flags() & ~Qt::ItemIsDropEnabled);
            value->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            const bool initial = column == 1 ? song.lastInitial : song.secondInitial;
            value->setBackground(initial ? Theme::initialColor(darkTheme) : color);
            value->setForeground(Theme::textColor(darkTheme));
            bool boldAge = false;
            if (scheduler.isShuffling() && scheduler.size() >= 5) {
                if (column == 1) {
                    boldAge = age < Scheduler::minimumLastAge(scheduler.size())
                              || forcedTracks[i];
                } else {
                    boldAge = age < Scheduler::minimumSecondAge(scheduler.size());
                }
            }
            QFont font = value->font();
            font.setBold(boldAge);
            value->setFont(font);
            value->setToolTip(QString("Stored playback counter: %1%2\n%3")
                .arg(static_cast<qlonglong>(timestamp))
                .arg(initial ? " (initial age)" : "")
                .arg(likelihood));
            songsList->setItem(static_cast<int>(i), column, value);
        }
        const auto length = trackLengths.find(song.path);
        auto *duration = new QTableWidgetItem(length == trackLengths.end()
            ? "--" : formatTime(length->second));
        duration->setFlags(duration->flags() & ~Qt::ItemIsDropEnabled);
        duration->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        duration->setBackground(song.path == currentPath
            ? Theme::playingColor(darkTheme) : color);
        duration->setForeground(Theme::textColor(darkTheme));
        duration->setToolTip(length == trackLengths.end()
            ? "Track length is still loading" : "Track length");
        songsList->setItem(static_cast<int>(i), 3, duration);
        if (song.path == currentPath)
            songsList->setCurrentCell(static_cast<int>(i), 0);
    }
    updateStatus();
}

fs::path PlayerWindow::historyPath() const { return playlistPath.parent_path() / ".vlc-shuffler-history.json"; }

void PlayerWindow::saveHistory() {
    if (!scheduler.saveHistory(historyPath()))
        QMessageBox::warning(this, "Save failed", "Could not save playback history:\n" +
                             QString::fromStdString(historyPath().string()));
}

// Normalize all window-closing paths: Stop, title-bar close, and Stop-after-this
// share this method. Natural completion does not save a resume override.
void PlayerWindow::closeEvent(QCloseEvent *event) {
    if (!closing) {
        closing = true;
        pollTimer->stop();
        // Manual close (Stop or title-bar X) replays the audible track next time,
        // including paused tracks and Previous previews. Natural completion does not.
        if (!finishedBeforeClose && !currentPath.empty())
            scheduler.setStoppedTrack(currentPath);
        hasStarted = false;
        isPaused = false;
        libvlc_media_player_stop(player);
        saveHistory();
    }
    QMainWindow::closeEvent(event);
}

void PlayerWindow::save() {
    saveHistory();
    if (!writePlaylist(playlistPath, scheduler))
        QMessageBox::warning(this, "Save failed", "Could not save playlist:\n" +
                             QString::fromStdString(playlistPath.string()));
}

void PlayerWindow::addFiles() {
    QStringList picked = QFileDialog::getOpenFileNames(
        this, "Add tracks", QString::fromStdString(playlistPath.parent_path().string()),
        "Audio/video files (*.mp3 *.mp4 *.MP3 *.MP4);;All files (*)");
    if (picked.isEmpty()) return;
    std::vector<std::string> additions;
    for (const auto &item : picked) {
        try {
            std::string path = absoluteFile(fs::path(item.toStdString()));
            bool present = false;
            for (std::size_t j = 0; j < scheduler.size(); ++j)
                if (scheduler.at(j).path == path) { present = true; break; }
            if (!present && std::find(additions.begin(), additions.end(), path) == additions.end())
                additions.push_back(path);
        } catch (const std::exception &e) {
            QMessageBox::warning(this, "Invalid file", e.what());
        }
    }
    if (additions.empty()) return;
    scheduler.addMany(additions);
    refreshList();
    save();
    if (!hasStarted) startOrResume();
}

void PlayerWindow::removeSelected() {
    const int i = songsList->currentRow();
    if (i < 0) return;
    const std::string removedPath = scheduler.at(static_cast<std::size_t>(i)).path;
    bool wasPlaying = removedPath == currentPath;
    if (removedPath == previousPath) previousPath.clear();
    previousButton->setEnabled(!previousPath.empty());
    scheduler.remove(static_cast<std::size_t>(i));
    if (wasPlaying) {
        libvlc_media_player_stop(player);
        hasStarted = false;
        currentPath.clear();
    }
    refreshList();
    save();
    if (wasPlaying) startNext();
}

void PlayerWindow::updatePlayPauseButton() {
    const bool playing = hasStarted && !isPaused;
    pauseButton->setIcon(Theme::mediaIcon(playing ? Theme::MediaIcon::Pause : Theme::MediaIcon::Play, darkTheme));
    pauseButton->setToolTip(playing ? "Pause" : "Play");
    pauseButton->setAccessibleName(playing ? "Pause" : "Play");
}

void PlayerWindow::togglePause() {
    if (!hasStarted) { startOrResume(); return; }
    isPaused = !isPaused;
    libvlc_media_player_set_pause(player, isPaused ? 1 : 0);
    updatePlayPauseButton();
}

PlayerWindow::PlayerWindow(fs::path playlist, std::vector<std::string> tracks, QWidget *parent,
                           const std::vector<const char *> &vlcArguments,
                           ShuffleWeight weight, bool startInShuffle)
        : QMainWindow(parent), playlistPath(std::move(playlist)) {
    const int savedTheme = appearanceSettings().value("appearance/theme",
        static_cast<int>(Theme::Mode::System)).toInt();
    if (savedTheme >= static_cast<int>(Theme::Mode::Light)
        && savedTheme <= static_cast<int>(Theme::Mode::System))
        themeMode = static_cast<Theme::Mode>(savedTheme);
    scheduler.addMany(tracks);
    scheduler.loadHistory(historyPath());
    scheduler.setWeightMode(weight);
    if (startInShuffle) scheduler.setShuffle(true);
    vlc = libvlc_new(static_cast<int>(vlcArguments.size()), vlcArguments.data());
    if (!vlc) throw std::runtime_error("Could not initialise libVLC");
    player = libvlc_media_player_new(vlc);
    if (!player) { libvlc_release(vlc); vlc = nullptr; throw std::runtime_error("Could not create VLC media player"); }

    setWindowTitle("VLC Music Shuffler");
    resize(900, 600);
    auto *central = new QWidget(this);
    auto *vertical = new QVBoxLayout(central);
    vertical->setContentsMargins(16, 12, 16, 12);
    vertical->setSpacing(8);
    nowPlaying = new QLabel("Nothing playing", central);
    nowPlaying->setWordWrap(true);
    auto *header = new QHBoxLayout();
    header->addWidget(nowPlaying, 1);
    themeSlider = new ThemeSlider(central);
    themeSlider->setObjectName("themeSlider");
    themeSlider->setAccessibleDescription("Light, dark, or system appearance");
    themeSlider->setRange(static_cast<int>(Theme::Mode::Light), static_cast<int>(Theme::Mode::System));
    themeSlider->setSingleStep(1);
    themeSlider->setPageStep(1);
    themeSlider->setFixedSize(132, 42);
    themeSlider->setValue(static_cast<int>(themeMode));
    header->addWidget(themeSlider, 0, Qt::AlignRight | Qt::AlignVCenter);
    vertical->addLayout(header);
    vertical->addWidget(new QLabel("Drag rows to reorder. Last / Second last: plays elapsed (including initial ages).", central));
    songsList = new PlaylistTable(central);
    songsList->setDragEnabled(true);
    songsList->setAcceptDrops(true);
    songsList->setDragDropMode(QAbstractItemView::InternalMove);
    songsList->setDragDropOverwriteMode(false);
    songsList->setDefaultDropAction(Qt::MoveAction);
    songsList->setDropIndicatorShown(true);
    songsList->moveRequested = [this](const std::string &path, int insertion) {
        std::size_t from = 0;
        while (from < scheduler.size() && scheduler.at(from).path != path) ++from;
        if (from == scheduler.size()) return;
        int to = insertion - (static_cast<int>(from) < insertion ? 1 : 0);
        to = std::clamp(to, 0, static_cast<int>(scheduler.size()) - 1);
        if (!scheduler.moveTrack(from, static_cast<std::size_t>(to))) return;
        refreshList();
        songsList->setCurrentCell(to, 0);
        save();
    };
    songsList->setColumnCount(4);
    songsList->setHorizontalHeaderLabels({"Track", "L", "S", "Length"});
    songsList->setAlternatingRowColors(true);
    songsList->setShowGrid(false);
    songsList->verticalHeader()->setVisible(false);
    songsList->horizontalHeader()->setStretchLastSection(false);
    songsList->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    songsList->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    songsList->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    songsList->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    songsList->setSelectionBehavior(QAbstractItemView::SelectRows);
    songsList->setSelectionMode(QAbstractItemView::SingleSelection);
    songsList->setEditTriggers(QAbstractItemView::NoEditTriggers);

    legend = new QLabel(central);
    legend->setWordWrap(true);
    vertical->addWidget(legend);
    vertical->addWidget(songsList);

    auto *timeline = new QHBoxLayout();
    seekSlider = new QSlider(Qt::Horizontal, central);
    seekSlider->setObjectName("seekSlider");
    seekSlider->setAccessibleName("Playback position");
    seekSlider->setRange(0, 10000);
    seekSlider->setTracking(false);
    seekSlider->setEnabled(false);
    timeToggleButton = new QPushButton("0:00", central);
    timeToggleButton->setObjectName("currentTimeButton");
    timeToggleButton->setAccessibleName("Current playback time");
    timeToggleButton->setAccessibleDescription("Elapsed playback time; click to show remaining time");
    timeToggleButton->setToolTip("Show remaining time");
    timeToggleButton->setFlat(true);
    timeToggleButton->setFixedWidth(QFontMetrics(timeToggleButton->font()).horizontalAdvance("-88888:88") + 12);
    durationLabel = new QLabel("0:00", central);
    durationLabel->setObjectName("durationLabel");
    durationLabel->setAlignment(Qt::AlignCenter);
    durationLabel->setFixedWidth(QFontMetrics(durationLabel->font()).horizontalAdvance("88888:88") + 12);
    timeline->addWidget(timeToggleButton);
    timeline->addWidget(seekSlider, 1);
    timeline->addWidget(durationLabel);
    vertical->addLayout(timeline);

    auto *controls = new QHBoxLayout();
    auto *add = new QPushButton("Add files", central);
    auto *remove = new QPushButton("Remove selected", central);
    previousButton = new QPushButton(Theme::mediaIcon(Theme::MediaIcon::Previous, darkTheme), "", central);
    previousButton->setAccessibleName("Previous");
    previousButton->setEnabled(false);
    previousButton->setToolTip("Previous: toggle between the last two tracks without changing play history");
    pauseButton = new QPushButton(central);
    updatePlayPauseButton();
    nextButton = new QPushButton(central);
    nextButton->setToolTip("Next");
    nextButton->setAccessibleName("Next");
    for (auto *button : {previousButton, pauseButton, nextButton}) {
        button->setIconSize(QSize(24, 24));
        button->setFixedSize(44, 36);
    }
    controls->addWidget(add);
    controls->addWidget(remove);
    controls->addWidget(previousButton);
    controls->addWidget(pauseButton);
    controls->addWidget(nextButton);
    auto *stop = new QPushButton(Theme::mediaIcon(Theme::MediaIcon::Stop, darkTheme), "", central);
    stop->setAccessibleName("Stop");
    stop->setToolTip("Stop and close now; restart this song from the beginning next time");
    stop->setIconSize(QSize(24, 24));
    stop->setFixedSize(44, 36);
    stopAfterButton = new QPushButton("Stop after this", central);
    stopAfterButton->setObjectName("stopAfterButton");
    stopAfterButton->setCheckable(true);
    stopAfterButton->setToolTip("Close the app when this song ends; click again to cancel");
    controls->addWidget(stop);
    controls->addWidget(stopAfterButton);
    controls->addStretch();
    connect(stop, &QPushButton::clicked, this, [this] { stopPlayback(); });
    connect(themeSlider, &QSlider::valueChanged, this, [this](int value) {
        themeMode = static_cast<Theme::Mode>(value);
        auto settings = appearanceSettings();
        settings.setValue("appearance/theme", value);
        settings.sync();
        applyTheme();
    });
    vertical->addLayout(controls);
    auto *volume = new QHBoxLayout();
    volumeSlider = new QSlider(Qt::Horizontal, central);
    volumeSlider->setObjectName("volumeSlider");
    volumeSlider->setAccessibleName("Volume");
    volumeSlider->setRange(0, 100);
    volumeSlider->setValue(100);
    auto *volumeLabel = new QLabel("100%", central);
    volume->addWidget(new QLabel("Volume", central));
    volume->addWidget(volumeSlider);
    volume->addWidget(volumeLabel);
    vertical->addLayout(volume);
    connect(volumeSlider, &QSlider::valueChanged, this, [this, volumeLabel](int value) {
        libvlc_audio_set_volume(player, value);
        volumeLabel->setText(QString::number(value) + "%");
    });
    connect(seekSlider, &QSlider::sliderMoved, this, [this](int value) {
        const auto duration = libvlc_media_player_get_length(player);
        updateTimeLabels(duration * value / 10000, duration);
    });
    connect(timeToggleButton, &QPushButton::clicked, this, [this] {
        showRemainingTime = !showRemainingTime;
        const auto duration = hasStarted ? libvlc_media_player_get_length(player) : 0;
        const auto elapsed = seekSlider->isSliderDown()
            ? duration * seekSlider->sliderPosition() / 10000
            : (hasStarted ? libvlc_media_player_get_time(player) : 0);
        updateTimeLabels(elapsed, duration);
    });
    // sliderMoved handles preview; actionTriggered also covers keyboard and groove clicks.
    connect(seekSlider, &QSlider::sliderReleased, this, [this] {
        if (libvlc_media_player_is_seekable(player))
            libvlc_media_player_set_position(player, seekSlider->sliderPosition() / 10000.0f);
    });
    connect(seekSlider, &QSlider::actionTriggered, this, [this](int) {
        if (!seekSlider->isSliderDown() && libvlc_media_player_is_seekable(player))
            libvlc_media_player_set_position(player, seekSlider->sliderPosition() / 10000.0f);
    });

    auto *modes = new QHBoxLayout();
    auto *loop = new QRadioButton("Loop", central);
    shuffleButton = new QRadioButton("Shuffle", central);
    loop->setChecked(!scheduler.isShuffling());
    shuffleButton->setChecked(scheduler.isShuffling());
    modes->addWidget(loop);
    modes->addWidget(shuffleButton);
    modes->addStretch();
    vertical->addLayout(modes);

    status = new QLabel(central);
    status->setWordWrap(true);
    vertical->addWidget(status);
    setCentralWidget(central);

    connect(add, &QPushButton::clicked, this, [this] { addFiles(); });
    connect(remove, &QPushButton::clicked, this, [this] { removeSelected(); });
    connect(pauseButton, &QPushButton::clicked, this, [this] { togglePause(); });
    connect(previousButton, &QPushButton::clicked, this, [this] { playPrevious(); });
    connect(nextButton, &QPushButton::clicked, this, [this] { startNext(); });
    connect(shuffleButton, &QRadioButton::toggled, this, [this](bool enabled) {
        scheduler.setShuffle(enabled);
        saveHistory();
        refreshList();
    });
    pollTimer = new QTimer(this);
    connect(pollTimer, &QTimer::timeout, this, [this] { pollPlayback(); });
    durationTimer = new QTimer(this);
    durationTimer->setInterval(500);
    connect(durationTimer, &QTimer::timeout, this, [this] { updateTrackLengths(); });
    qApp->installEventFilter(this);
    uiReady = true;
    applyTheme();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
            this, [this](Qt::ColorScheme) { applyTheme(); });
#endif
    pollTimer->start(250);
    durationTimer->start();
    updateTrackLengths();
    if (scheduler.size() > 0) QTimer::singleShot(0, this, [this] { if (!closing) startOrResume(); });
}

PlayerWindow::~PlayerWindow() {
    if (durationTimer) durationTimer->stop();
    for (auto &[path, media] : pendingTrackLengths) {
        libvlc_media_parse_stop(media);
        libvlc_media_release(media);
    }
    pendingTrackLengths.clear();
    if (pollTimer) pollTimer->stop();
    if (player) { libvlc_media_player_stop(player); libvlc_media_player_release(player); }
    if (vlc) libvlc_release(vlc);
}

void PlayerWindow::changeEvent(QEvent *event) {
    QMainWindow::changeEvent(event);
    if (uiReady && (event->type() == QEvent::ApplicationPaletteChange
        || event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange))
        applyTheme();
}

void PlayerWindow::applyTheme() {
    darkTheme = Theme::isDark(themeMode);
    setPalette(Theme::palette(darkTheme));
    stopAfterButton->setStyleSheet(QString(
        "QPushButton { color: %1; border: 1px solid palette(mid); border-radius: 4px; padding: 5px 12px; }"
        "QPushButton:checked { border: 2px solid #c62828; }")
        .arg(Theme::textColor(darkTheme).name()));
    if (themeSlider) {
        const QString name = QString::fromLatin1(Theme::modeName(themeMode));
        themeSlider->setToolTip("Appearance: " + name);
        themeSlider->setAccessibleName("Appearance: " + name);
        const QString track = darkTheme ? "#30353d" : "#e2e7ee";
        const QString border = darkTheme ? "#59616d" : "#c2cad5";
        const QString window = darkTheme ? "#20242a" : "#ffffff";
        const QString accent = darkTheme ? "#7599dc" : "#3977bd";
        themeSlider->setStyleSheet(QString(
            "QSlider::groove:horizontal { height: 32px; background: %1; "
            "border: 1px solid %2; border-radius: 10px; margin: 0 4px; }"
            "QSlider::sub-page:horizontal, QSlider::add-page:horizontal { background: transparent; }"
            "QSlider::handle:horizontal { width: 34px; margin: 0 -2px; border-radius: 8px; "
            "background: %3; border: 2px solid %4; }"
            "QSlider::handle:horizontal:hover { background: %5; }"
            "QSlider::handle:horizontal:pressed { background: %4; }")
            .arg(track, border, window, accent, track));
        themeSlider->update();
    }
    previousButton->setIcon(Theme::mediaIcon(Theme::MediaIcon::Previous, darkTheme));
    nextButton->setIcon(Theme::mediaIcon(Theme::MediaIcon::Next, darkTheme));
    updatePlayPauseButton();
    const auto colors = Theme::palette(darkTheme);
    songsList->setPalette(colors);
    songsList->horizontalHeader()->setPalette(colors);
    songsList->verticalHeader()->setPalette(colors);
    songsList->setStyleSheet(QString(
        "QTableWidget { background-color: %1; alternate-background-color: %5; color: %2; gridline-color: %3; outline: none; }"
        "QHeaderView { background-color: %4; }"
        "QHeaderView::section, QTableCornerButton::section { background-color: %4; color: %2; "
        "border: 1px solid %3; padding: 3px; }")
        .arg(colors.color(QPalette::Base).name(), Theme::textColor(darkTheme).name(),
             colors.color(QPalette::Mid).name(), colors.color(QPalette::Button).name(),
             colors.color(QPalette::AlternateBase).name()));
    auto swatch = [this](const QColor &background, const QString &text) {
        return QString("<span style='background:%1;color:%2'> %3 </span>")
            .arg(background.name(), Theme::textColor(darkTheme).name(), text);
    };
    legend->setText(swatch(Theme::initialColor(darkTheme), "Gray: initial age") + " &nbsp; "
        + swatch(Theme::trackColor(0, false, darkTheme), "Red: cannot be picked next") + " &nbsp; "
        + swatch(Theme::trackColor(0, true, darkTheme), "Yellow") + " → "
        + swatch(Theme::trackColor(1, true, darkTheme), "Green: higher relative likelihood")
        + "<br>Hover for probability. In Loop mode (or fewer than 5 tracks), only the next track is eligible.");
    const int selected = songsList->currentRow();
    refreshList();
    if (selected >= 0 && selected < songsList->rowCount()) songsList->setCurrentCell(selected, 0);
}

bool PlayerWindow::eventFilter(QObject *watched, QEvent *event) {
    // Explicit window palettes may suppress QWidget palette propagation.
    // Listen to the application as well to follow platform palette changes.
    if (uiReady && watched == qApp && event->type() == QEvent::ApplicationPaletteChange)
        applyTheme();
    return QMainWindow::eventFilter(watched, event);
}
