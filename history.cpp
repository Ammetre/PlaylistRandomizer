#include "scheduler.h"
#include <QFile>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <unordered_map>
#include <stdexcept>

// History is persisted independently from the M3U. JSON integer counters are
// written as strings to preserve 64-bit values in JavaScript-style parsers.
bool Scheduler::saveHistory(const fs::path &path) const {
    QJsonArray entries;
    for (const auto &song : songs) {
        entries.append(QJsonObject{
            {"path", QString::fromStdString(song.path)},
            {"last", QString::number(static_cast<qlonglong>(song.last))},
            {"lastInitial", song.lastInitial},
            {"secondInitial", song.secondInitial},
            {"second", QString::number(static_cast<qlonglong>(song.second))}});
    }
    QJsonObject state{
        {"version", 1},
        {"clock", QString::number(static_cast<qlonglong>(clock))},
        {"nextPath", songs.empty() ? QString() : QString::fromStdString(songs[loopNext].path)},
        {"shuffle", shuffle},
        {"resumePath", QString::fromStdString(resumePath)},
        {"songs", entries}};
    QSaveFile file(QString::fromStdString(path.string()));
    if (!file.open(QIODevice::WriteOnly)) return false;
    const QByteArray data = QJsonDocument(state).toJson();
    if (file.write(data) != data.size()) { file.cancelWriting(); return false; }
    return file.commit();
}

void Scheduler::loadHistory(const fs::path &path) {
    QFile file(QString::fromStdString(path.string()));
    if (!file.exists()) return;
    auto invalid = [] { throw std::runtime_error("Invalid playback history"); };
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("Cannot read playback history: " + path.string());
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) invalid();
    const auto state = document.object();
    if (state.value("version").toInt() != 1 || !state.value("songs").isArray()
        || !state.value("shuffle").isBool() || !state.value("nextPath").isString()) invalid();
    auto integer = [&](const QJsonValue &value) -> i64 {
        bool ok = false;
        const i64 result = value.toString().toLongLong(&ok);
        // Leave ample room for age calculations and subsequent plays.
        if (!ok || result < -(i64(1) << 50) || result > (i64(1) << 50)) invalid();
        return result;
    };
    const i64 restoredClock = integer(state.value("clock"));
    if (restoredClock < 0) invalid();
    std::unordered_map<std::string, Song> history;
    for (const auto &entry : state.value("songs").toArray()) {
        if (!entry.isObject()) invalid();
        const auto object = entry.toObject();
        const auto songPath = object.value("path").toString().toStdString();
        const i64 last = integer(object.value("last"));
        const i64 second = integer(object.value("second"));
        if (songPath.empty() || second > last || last > restoredClock
            || !history.emplace(songPath, Song{songPath, last, second,
                object.value("lastInitial").toBool(last <= 0),
                object.value("secondInitial").toBool(second <= 0)}).second) invalid();
    }
    // Validate the whole file before changing live state. Match by path so
    // playlist edits cannot attach one track's history to another track.
    clock = restoredClock;
    const i64 n = static_cast<i64>(songs.size());
    loopNext = 0;
    for (std::size_t i = 0; i < songs.size(); ++i) {
        auto found = history.find(songs[i].path);
        if (found != history.end()) songs[i] = found->second;
        else { songs[i].last = clock - n; songs[i].second = clock - 2 * n; }
        if (songs[i].path == state.value("nextPath").toString().toStdString()) loopNext = i;
    }
    resumePath.clear();
    const auto savedResume = state.value("resumePath").toString().toStdString();
    for (const auto &song : songs)
        if (song.path == savedResume) { resumePath = savedResume; break; }
    shuffle = state.value("shuffle").toBool();
    rebuild();
}
