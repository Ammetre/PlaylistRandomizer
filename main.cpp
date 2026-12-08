#include "player_window.h"
#include "playlist.h"
#include "command_line.h"
#include <iostream>
#include <QApplication>
#include <QMessageBox>
#include <stdexcept>

// Application entry point: validate launch arguments, load or create the
// playlist, then let Qt own the window and event loop lifecycle.
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setStyle("Fusion");
    LaunchOptions options;
    try {
        options = parseArguments(std::vector<std::string>(argv + 1, argv + argc));
    } catch (const std::invalid_argument &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    try {
        fs::path root = fs::absolute(options.folder).lexically_normal();
        if (!fs::is_directory(root))
            throw std::runtime_error("Not a directory: " + root.string());
        fs::path playlist = root / "playlist.m3u";
        const bool exists = fs::exists(playlist);
        auto tracks = exists ? readPlaylist(playlist) : scanDirectory(root);
        if (!exists) {
            Scheduler temp;
            temp.addMany(tracks);
            if (!writePlaylist(playlist, temp))
                throw std::runtime_error("Could not create " + playlist.string());
        }
        PlayerWindow window(playlist, std::move(tracks), nullptr, {}, options.weight, options.explicitWeight);
        window.show();
        return app.exec();
    } catch (const std::exception &e) {
        QMessageBox::critical(nullptr, "Error", QString::fromUtf8(e.what()));
        return 1;
    }
}
