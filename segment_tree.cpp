#include "segment_tree.h"

// The tree combines count and sums at each node. This lets age-squared weight
// be queried without maintaining or updating one weight per song independently.
SegmentTree::Node SegmentTree::combine(const Node &a, const Node &b) {
    Node c;
    if (a.minimumLast <= b.minimumLast) {
        c.minimumLast = a.minimumLast;
        c.minimumIndex = a.minimumIndex;
    } else {
        c.minimumLast = b.minimumLast;
        c.minimumIndex = b.minimumIndex;
    }
    c.count = a.count + b.count;
    c.sumLast = a.sumLast + b.sumLast;
    c.sumLastSquared = a.sumLastSquared + b.sumLastSquared;
    return c;
}

// Closed-form sum of (clock-last)^2 over the songs represented by one node.
i128 SegmentTree::weight(const Node &node, i64 clock) {
    const i128 t = clock;
    return node.count * t * t - 2 * t * node.sumLast + node.sumLastSquared;
}

void SegmentTree::build(std::size_t p, std::size_t lo, std::size_t hi,
               const std::vector<Song> &songs, const std::vector<bool> &active) {
    if (hi - lo == 1) {
        const std::size_t index = lo;
        const Song &song = songs[index];
        Node &node = tree[p];
        node.minimumLast = song.last;
        node.minimumIndex = index;
        node.count = active[index] ? 1 : 0;
        node.sumLast = active[index] ? i128(song.last) : 0;
        node.sumLastSquared = active[index] ? i128(song.last) * song.last : 0;
        return;
    }
    const std::size_t mid = lo + (hi - lo) / 2;
    build(p * 2, lo, mid, songs, active);
    build(p * 2 + 1, mid, hi, songs, active);
    tree[p] = combine(tree[p * 2], tree[p * 2 + 1]);
}

void SegmentTree::set(std::size_t p, std::size_t lo, std::size_t hi,
             std::size_t index, const Song &song, bool active) {
    if (hi - lo == 1) {
        Node &node = tree[p];
        node.minimumLast = song.last;
        node.minimumIndex = index;
        node.count = active ? 1 : 0;
        node.sumLast = active ? i128(song.last) : 0;
        node.sumLastSquared = active ? i128(song.last) * song.last : 0;
        return;
    }
    const std::size_t mid = lo + (hi - lo) / 2;
    if (index < mid) {
        set(p * 2, lo, mid, index, song, active);
    } else {
        set(p * 2 + 1, mid, hi, index, song, active);
    }
    tree[p] = combine(tree[p * 2], tree[p * 2 + 1]);
}

std::size_t SegmentTree::sample(std::size_t p, std::size_t lo, std::size_t hi,
                       i64 clock, u128 &ticket) const {
    if (hi - lo == 1) return lo;
    const std::size_t mid = lo + (hi - lo) / 2;
    const u128 leftWeight = static_cast<u128>(weight(tree[p * 2], clock));
    if (ticket < leftWeight) {
        return sample(p * 2, lo, mid, clock, ticket);
    }
    ticket -= leftWeight;
    return sample(p * 2 + 1, mid, hi, clock, ticket);
}

void SegmentTree::rebuild(const std::vector<Song> &songs,
                 const std::vector<bool> &active) {
    n = songs.size();
    tree.assign(n ? 4 * n : 0, Node{});
    if (n) build(1, 0, n, songs, active);
}

void SegmentTree::update(std::size_t index, const Song &song, bool active) {
    if (n) set(1, 0, n, index, song, active);
}

std::pair<std::size_t, i64> SegmentTree::oldest() const {
    return {tree[1].minimumIndex, tree[1].minimumLast};
}

i128 SegmentTree::totalWeight(i64 clock) const {
    return n ? weight(tree[1], clock) : 0;
}

std::size_t SegmentTree::sample(i64 clock, u128 ticket) const {
    return sample(1, 0, n, clock, ticket);
}
