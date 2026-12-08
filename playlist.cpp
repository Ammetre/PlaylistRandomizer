#include "playlist.h"
#include <QString>
#include <QSaveFile>
#include <QTextStream>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <unordered_set>

// Discovers supported media, validates/normalizes paths, and reads/writes the
// on-disk playlist without attaching playback-history state to filesystem rows.
bool isMediaFile(const fs::path &path) {
    QString ext = QString::fromStdString(path.extension().string()).toLower();
    return ext == ".mp3" || ext == ".mp4";
}

std::string absoluteFile(const fs::path &path) {
    std::error_code ec;
    auto absolute = fs::absolute(path, ec);
    if (ec || !fs::is_regular_file(absolute)) {
        throw std::runtime_error("Not a regular file: " + path.string());
    }
    return absolute.lexically_normal().string();
}

std::vector<std::string> scanDirectory(const fs::path &root) {
    std::vector<std::string> result;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    for (; it != end; it.increment(ec)) {
        if (ec) { ec.clear(); continue; }
        if (it->is_regular_file(ec) && !ec && isMediaFile(it->path())) {
            try { result.push_back(absoluteFile(it->path())); }
            catch (const std::exception &) {}
        }
        ec.clear();
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

std::vector<std::string> readPlaylist(const fs::path &playlist) {
    std::ifstream stream(playlist);
    if (!stream) throw std::runtime_error("Cannot read " + playlist.string());
    std::vector<std::string> result;
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // M3U comment/header lines begin with '#'; preserve spaces in filenames.
        if (line.empty() || line[0] == '#') continue;
        fs::path path(line);
        if (path.is_relative()) path = playlist.parent_path() / path;
        try { result.push_back(absoluteFile(path)); }
        catch (const std::exception &) {
            std::cerr << "Skipping missing file in playlist: " << path << '\n';
        }
    }
    // Keep original order. Avoid two entries for the same path.
    std::vector<std::string> unique;
    std::unordered_set<std::string> seen;
    for (const auto &path : result) {
        if (seen.insert(path).second) unique.push_back(path);
    }
    return unique;
}

bool writePlaylist(const fs::path &playlist, const Scheduler &scheduler) {
    QSaveFile file(QString::fromStdString(playlist.string()));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    QTextStream stream(&file);
    stream << "#EXTM3U\n";
    for (std::size_t i = 0; i < scheduler.size(); ++i)
        stream << QString::fromStdString(scheduler.at(i).path) << '\n';
    stream.flush();
    if (stream.status() != QTextStream::Ok) { file.cancelWriting(); return false; }
    return file.commit();
}

