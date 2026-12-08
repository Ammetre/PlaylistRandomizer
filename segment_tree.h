#pragma once
#include "song.h"
#include <vector>
#include <limits>
#include <utility>

// Stores aggregate sums for eligible tracks so weighted sampling and the
// oldest-track override do not require scanning every song on each choice.
// weight(t) = count*t^2 - 2*t*sum(last) + sum(last^2).
class SegmentTree {
    struct Node {
        i64 minimumLast = std::numeric_limits<i64>::max();
        std::size_t minimumIndex = 0;
        i128 count = 0;
        i128 sumLast = 0;
        i128 sumLastSquared = 0;
    };

    std::size_t n = 0;
    std::vector<Node> tree;

    static Node combine(const Node &a, const Node &b);

    static i128 weight(const Node &node, i64 clock);

    void build(std::size_t p, std::size_t lo, std::size_t hi,
               const std::vector<Song> &songs, const std::vector<bool> &active);

    void set(std::size_t p, std::size_t lo, std::size_t hi,
             std::size_t index, const Song &song, bool active);

    std::size_t sample(std::size_t p, std::size_t lo, std::size_t hi,
                       i64 clock, u128 &ticket) const;

public:
    void rebuild(const std::vector<Song> &songs,
                 const std::vector<bool> &active);

    void update(std::size_t index, const Song &song, bool active);

    std::pair<std::size_t, i64> oldest() const;

    i128 totalWeight(i64 clock) const;

    std::size_t sample(i64 clock, u128 ticket) const;
};
