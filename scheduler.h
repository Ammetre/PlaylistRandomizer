#pragma once
#include "segment_tree.h"
#include <queue>
#include <random>

// Owns playlist order, shuffle state, persisted playback counters, and the
// random-weighted selection algorithm. UI and VLC code should not advance this
// state directly; use Scheduler::next() for a recorded selection.
enum class ShuffleWeight { Quadratic, ThreeHalves };

class Scheduler {
    struct Event {
        i64 when;
        std::size_t index;
        bool operator>(const Event &other) const {
            return when != other.when ? when > other.when : index > other.index;
        }
    };

    std::vector<Song> songs;
    // active[i] is true when song i is eligible for weighted shuffle now.
    std::vector<bool> active;
    std::priority_queue<Event, std::vector<Event>, std::greater<Event>> pending;
    SegmentTree tree;
    std::mt19937_64 rng{std::random_device{}()};
    i64 clock = 0;
    std::size_t loopNext = 0;
    bool shuffle = false;
    ShuffleWeight weightMode = ShuffleWeight::ThreeHalves;
    std::string resumePath;

    i64 eligibleAt(std::size_t i) const;

public:
    static i64 minimumLastAge(std::size_t n);

    static i64 minimumSecondAge(std::size_t n);

private:

    void rebuild();

    void activateDue();

    u128 uniformBelow(u128 bound);

public:
    std::size_t size() const;
    const std::string &stoppedTrack() const { return resumePath; }
    void setStoppedTrack(const std::string &path);

    i64 playbackClock() const;
    bool isShuffling() const;
    const Song &at(std::size_t i) const { return songs.at(i); }

    // Preview the exact next-pick distribution without changing scheduler state.
    std::vector<double> nextChances() const;

    void setShuffle(bool enabled);
    void setWeightMode(ShuffleWeight mode) { weightMode = mode; }
    ShuffleWeight weight() const { return weightMode; }

    void add(const std::string &path);

    void addMany(const std::vector<std::string> &paths);

    bool remove(std::size_t index);

    bool moveTrack(std::size_t from, std::size_t to);

    // Select and record the play in a single operation.
    std::size_t next();

    // Store integers as strings to preserve all 64 bits in JSON.
    bool saveHistory(const fs::path &path) const;

    void loadHistory(const fs::path &path);

    void print() const;
};
