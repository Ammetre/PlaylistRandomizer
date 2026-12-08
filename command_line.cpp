#include "command_line.h"
#include <stdexcept>

LaunchOptions parseArguments(const std::vector<std::string> &arguments) {
    if (arguments.size() == 1) return {arguments[0], ShuffleWeight::ThreeHalves, false};
    if (arguments.size() == 2) {
        auto isWeight = [](const std::string &value) { return value == "s" || value == "q"; };
        // Prefer a trailing selector; use ./s or ./q for folders with those names.
        const int selector = isWeight(arguments[1]) ? 1 : 0;
        if (isWeight(arguments[selector]))
            return {arguments[1 - selector], arguments[selector] == "s"
                ? ShuffleWeight::ThreeHalves : ShuffleWeight::Quadratic, true};
    }
    throw std::invalid_argument(
        "Usage: vlc_shuffler /path/to/music [s|q]\n"
        "  s: shuffle with age^1.5\n"
        "  q: shuffle with age^2\n"
        "Without a selector: age^1.5, with the saved Loop/Shuffle mode.");
}
