#pragma once
#include "scheduler.h"

struct LaunchOptions {
    fs::path folder;
    ShuffleWeight weight = ShuffleWeight::ThreeHalves;
    bool explicitWeight = false;
};

// Arguments exclude argv[0]. Accept <folder> [s|q] or <s|q> <folder>.
// Parsing is deliberately separated from Qt and filesystem setup so the
// command-line rules remain easy to test and reason about.
LaunchOptions parseArguments(const std::vector<std::string> &arguments);
