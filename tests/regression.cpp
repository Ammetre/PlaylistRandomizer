#include "scheduler.h"
#include "command_line.h"
#include "playlist.h"
#include "player_window.h"
#include "theme.h"
#include <QApplication>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTableWidget>
#include <QStyleHints>
#include <QEventLoop>
#include <QTimer>
#include <QSlider>
#include <QFile>
#include <fstream>
#include <iostream>
#include <cmath>
#include <stdexcept>

static void check(bool passed, const char *message) {
    if (!passed) throw std::runtime_error(message);
}

static void historyAndReorder(const fs::path &root) {
    std::vector<std::string> paths;
    for (int i = 0; i < 6; ++i) {
        const auto path = (root / (std::to_string(i) + ".mp3")).string();
        std::ofstream(path).put('x');
        paths.push_back(path);
    }
    Scheduler scheduler;
    scheduler.addMany(paths);
    for (int i = 0; i < 8; ++i) scheduler.next();
    const auto clock = scheduler.playbackClock();
    const Song moved = scheduler.at(0);
    scheduler.setStoppedTrack(paths[1]);
    check(scheduler.moveTrack(0, 5), "Move to end failed");
    check(scheduler.at(5).path == moved.path && scheduler.at(5).last == moved.last
          && scheduler.at(5).second == moved.second, "Move changed history");
    check(scheduler.playbackClock() == clock, "Move changed clock");
    check(writePlaylist(root / "playlist.m3u", scheduler), "Playlist save failed");
    check(scheduler.saveHistory(root / "history.json"), "History save failed");
    Scheduler restored;
    restored.addMany(readPlaylist(root / "playlist.m3u"));
    restored.loadHistory(root / "history.json");
    check(restored.stoppedTrack() == paths[1], "Stop override lost");
    check(restored.playbackClock() == clock, "Clock not restored");
    for (std::size_t i = 0; i < scheduler.size(); ++i) {
        const auto &a = scheduler.at(i); const auto &b = restored.at(i);
        check(a.path == b.path && a.last == b.last && a.second == b.second
              && a.lastInitial == b.lastInitial && a.secondInitial == b.secondInitial,
              "History round trip failed");
    }
    check(restored.at(restored.next()).path == paths[2], "Loop order after move incorrect");
    restored.setShuffle(true);
    for (int i = 0; i < 200; ++i) {
        restored.moveTrack(5, 0);
        const auto chances = restored.nextChances();
        double sum = 0;
        for (double chance : chances) sum += chance;
        check(std::abs(sum - 1) < 1e-10, "Probabilities do not sum to one");
        check(chances[restored.next()] > 0, "Selected an ineligible track");
    }
    { std::ofstream invalid(root / "history.json"); invalid << "{broken"; }
    bool rejected = false;
    try { restored.loadHistory(root / "history.json"); }
    catch (const std::runtime_error &) { rejected = true; }
    check(rejected, "Corrupt history accepted");
}

static void weightModes(const fs::path &root) {
    const auto stateFile = root / "weights.json";
    const std::vector<std::string> paths = {"a", "b", "c", "d", "e"};
    auto fixture = [&](bool forceOldest) {
        std::ofstream file(stateFile);
        file << "{\"version\":1,\"clock\":\"20\",\"shuffle\":true,\"nextPath\":\"c\",\"songs\":[";
        for (int i = 0; i < 5; ++i) {
            if (i) file << ',';
            const int last = i == 0 ? (forceOldest ? 9 : 16) : (i == 1 ? 12 : 19);
            file << "{\"path\":\"" << paths[i] << "\",\"last\":\"" << last
                 << "\",\"second\":\"0\"}";
        }
        file << "]}";
    };
    for (auto mode : {ShuffleWeight::Quadratic, ShuffleWeight::ThreeHalves}) {
        fixture(false);
        Scheduler scheduler; scheduler.addMany(paths); scheduler.setWeightMode(mode);
        scheduler.loadHistory(stateFile);
        const auto chances = scheduler.nextChances();
        const double expected = mode == ShuffleWeight::Quadratic ? 0.8
            : std::pow(8.0, 1.5) / (std::pow(4.0, 1.5) + std::pow(8.0, 1.5));
        check(std::abs(chances[1] - expected) < 1e-12, "Wrong displayed exponent probabilities");
        check(chances[2] == 0 && chances[3] == 0 && chances[4] == 0, "Ineligible track has weight");
        int older = 0;
        const int trials = 12000;
        for (int trial = 0; trial < trials; ++trial) {
            // Restore the same ages without resetting the random generator.
            scheduler.loadHistory(stateFile);
            const auto picked = scheduler.next();
            check(picked < 2, "Sampler chose an ineligible track");
            older += picked == 1;
            check(scheduler.playbackClock() == 21, "Rejection advanced clock more than once");
            check(scheduler.at(picked).last == 21
                && scheduler.at(picked).second == (picked == 0 ? 16 : 12), "Wrong accepted-track history");
            check(scheduler.at(1 - picked).last == (picked == 0 ? 12 : 16), "Rejected track history changed");
        }
        check(std::abs(double(older) / trials - expected) < 0.025, "Sampled distribution differs from weights");
        fixture(true); scheduler.loadHistory(stateFile);
        check(scheduler.nextChances()[0] == 1 && scheduler.next() == 0, "Forced oldest changed");
        fixture(false); scheduler.loadHistory(stateFile); scheduler.setShuffle(false);
        check(scheduler.next() == 2, "Loop changed with exponent");
        Scheduler small; small.addMany({"a", "b", "c", "d"}); small.setWeightMode(mode);
        small.loadHistory(stateFile);
        check(small.next() == 2, "Small-playlist sequential fallback changed");
    }
}

static void thresholdBoundaries(const fs::path &root) {
    const auto filePath = root / "thresholds.json";
    for (int n : {5, 6}) {
        std::vector<std::string> paths;
        for (int i = 0; i < n; ++i) paths.push_back(std::to_string(i));
        const int lastMinimum = (n + 1) / 2;
        const int secondMinimum = (5 * n + 3) / 4;
        auto fixture = [&](int firstAge, int secondAge) {
            std::ofstream file(filePath);
            file << "{\"version\":1,\"clock\":\"100\",\"shuffle\":true,\"nextPath\":\"0\",\"songs\":[";
            for (int i = 0; i < n; ++i) {
                if (i) file << ',';
                file << "{\"path\":\"" << paths[i] << "\",\"last\":\""
                     << 100 - (i == 0 ? firstAge : (i == 1 ? n + 1 : 1))
                     << "\",\"second\":\"" << (i == 0 ? 100 - secondAge : 0) << "\"}";
            }
            file << "]}";
        };
        for (auto mode : {ShuffleWeight::Quadratic, ShuffleWeight::ThreeHalves}) {
            Scheduler scheduler; scheduler.addMany(paths); scheduler.setWeightMode(mode);
            fixture(lastMinimum, secondMinimum - 1); scheduler.loadHistory(filePath);
            check(scheduler.nextChances()[0] == 0 && scheduler.next() == 1,
                  "Track eligible below ceil(5N/4) second age");
            fixture(lastMinimum, secondMinimum); scheduler.loadHistory(filePath);
            check(scheduler.nextChances()[0] > 0, "Track ineligible at ceil(5N/4) second age");
            fixture(2 * n, 2 * n); scheduler.loadHistory(filePath);
            check(scheduler.nextChances()[0] < 1, "Oldest forced before 2N+1");
            fixture(2 * n + 1, 2 * n + 1); scheduler.loadHistory(filePath);
            check(scheduler.nextChances()[0] == 1 && scheduler.next() == 0,
                  "Oldest not forced at 2N+1");
        }
    }
}

static void cliOptions() {
    const auto defaults = parseArguments({"./music"});
    check(defaults.weight == ShuffleWeight::ThreeHalves && !defaults.explicitWeight, "CLI default changed");
    for (auto selector : {std::string("s"), std::string("q")}) {
        for (const auto &args : {std::vector<std::string>{"./music", selector},
                                 std::vector<std::string>{selector, "./music"}}) {
            const auto options = parseArguments(args);
            check(options.folder == "./music" && options.explicitWeight, "CLI folder not parsed");
            check(options.weight == (selector == "s" ? ShuffleWeight::ThreeHalves : ShuffleWeight::Quadratic),
                  "Wrong CLI exponent");
        }
    }
    for (const auto &args : {std::vector<std::string>{}, {"./music", "x"}, {"./music", "s", "extra"}}) {
        bool rejected = false;
        try { parseArguments(args); } catch (const std::invalid_argument &) { rejected = true; }
        check(rejected, "Invalid CLI options accepted");
    }
}

static void checkIcon(const QIcon &icon, bool dark) {
    const auto image = icon.pixmap(24, 24).toImage();
    int solid = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const auto color = image.pixelColor(x, y);
            if (color.alpha() < 250) continue;
            ++solid;
            check(color.red() == (dark ? 255 : 0) && color.green() == color.red()
                  && color.blue() == color.red(), "Icon is not pure black/white");
        }
    check(solid > 20, "Empty icon");
}

static void themes(const fs::path &root) {
    PlayerWindow window(root / "empty.m3u", {}, nullptr, {"--aout=dummy", "--no-video"});
    window.show();
    for (bool dark : {false, true, false}) {
        // Offscreen Qt has no desktop theme; emulate platform palette changes.
        QPalette platformPalette = QApplication::palette();
        platformPalette.setColor(QPalette::Window, dark ? Qt::black : Qt::white);
        QApplication::setPalette(platformPalette);
        QApplication::processEvents();
        check(Theme::systemIsDark() == dark, "Platform theme not detected");
        check((window.palette().color(QPalette::Window).lightness() < 128) == dark,
              "Window did not follow theme change");
        for (auto *button : window.findChildren<QPushButton *>()) {
            const auto name = button->accessibleName();
            if (name == "Previous" || name == "Next" || name == "Play") checkIcon(button->icon(), dark);
        }
        for (auto icon : {Theme::MediaIcon::Play, Theme::MediaIcon::Pause,
                          Theme::MediaIcon::Previous, Theme::MediaIcon::Next})
            checkIcon(Theme::mediaIcon(icon, dark), dark);
    }
    window.close();
}

static void waitForEvents(int milliseconds) {
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

static QPushButton *button(PlayerWindow &window, const QString &name) {
    for (auto *candidate : window.findChildren<QPushButton *>())
        if (candidate->accessibleName() == name || candidate->text() == name) return candidate;
    throw std::runtime_error("Missing transport button");
}

static void transport(const fs::path &root) {
    fs::create_directory(root);
    std::vector<std::string> paths;
    for (int i = 0; i < 3; ++i) {
        const auto path = (root / (std::to_string(i) + ".wav")).string();
        std::ofstream file(path, std::ios::binary);
        auto number = [&](unsigned value, int bytes) {
            for (int j = 0; j < bytes; ++j) file.put(static_cast<char>((value >> (8*j)) & 255));
        };
        file.write("RIFF", 4); number(36 + 48000, 4); file.write("WAVEfmt ", 8);
        number(16, 4); number(1, 2); number(1, 2); number(8000, 4);
        number(16000, 4); number(2, 2); number(16, 2);
        file.write("data", 4); number(48000, 4);
        const std::string silence(48000, '\0'); file.write(silence.data(), silence.size());
        paths.push_back(path);
    }
    const auto historyPath = root / ".vlc-shuffler-history.json";
    auto history = [&] {
        Scheduler state; state.addMany(paths); state.loadHistory(historyPath); return state;
    };
    {
        PlayerWindow window(root / "playlist.m3u", paths, nullptr, {"--aout=dummy", "--no-video"});
        window.show(); waitForEvents(250);
        button(window, "Next")->click(); waitForEvents(250);
        const auto before = history();
        button(window, "Previous")->click(); waitForEvents(150);
        button(window, "Previous")->click(); waitForEvents(150);
        const auto after = history();
        check(after.playbackClock() == before.playbackClock(), "Previous advanced clock");
        for (std::size_t i = 0; i < paths.size(); ++i)
            check(after.at(i).last == before.at(i).last && after.at(i).second == before.at(i).second,
                  "Previous changed counters");
        button(window, "Pause")->click(); checkIcon(button(window, "Play")->icon(), Theme::systemIsDark());
        button(window, "Play")->click(); checkIcon(button(window, "Pause")->icon(), Theme::systemIsDark());
        button(window, "Stop")->click();
        check(!window.isVisible(), "Stop did not close immediately");
        check(history().stoppedTrack() == paths[1], "Stop did not save current song");
        check(history().playbackClock() == 2, "Stop changed counters");
    }
    {
        PlayerWindow window(root / "playlist.m3u", paths, nullptr, {"--aout=dummy", "--no-video"});
        window.show(); waitForEvents(300);
        button(window, "Pause")->click();
        button(window, "Stop after this")->click();
        window.close(); // Same closeEvent as the title-bar X; overrides pending auto-close.
        check(!window.isVisible(), "Title-bar close did not hide window");
        check(history().stoppedTrack() == paths[1], "Title-bar close did not save paused track");
        check(history().playbackClock() == 2, "Title-bar close changed counters");
    }
    {
        PlayerWindow window(root / "playlist.m3u", paths, nullptr, {"--aout=dummy", "--no-video"});
        window.show(); waitForEvents(300);
        const auto resumed = history();
        check(resumed.playbackClock() == 2 && resumed.stoppedTrack().empty(),
              "Stop restart changed clock or failed to consume override");
        check(window.findChild<QTableWidget *>()->currentRow() == 1, "Restart did not select stopped track");
        button(window, "Stop after this")->click();
        auto *seek = window.findChild<QSlider *>("seekSlider");
        check(seek && seek->isEnabled(), "Seek not enabled for WAV");
        seek->setSliderPosition(9500); seek->triggerAction(QAbstractSlider::SliderMove);
        for (int i = 0; i < 30 && window.isVisible(); ++i) waitForEvents(100);
        check(!window.isVisible(), "Stop after this did not close window");
        check(history().playbackClock() == 2, "Stop after this advanced clock");
        check(history().stoppedTrack().empty(), "Auto-close saved completed song for replay");
    }
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setStyle("Fusion");
    app.setQuitOnLastWindowClosed(false);
    try {
        QTemporaryDir directory;
        check(directory.isValid(), "Cannot create temporary folder");
        const fs::path root = directory.path().toStdString();
        cliOptions();
        weightModes(root);
        thresholdBoundaries(root);
        historyAndReorder(root);
        themes(root);
        transport(root / "transport");
        std::cout << "CLI, both weight distributions, history, reorder, scheduling, transport, dynamic themes, and icon checks passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
