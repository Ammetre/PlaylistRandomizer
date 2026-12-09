#include "scheduler.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

i64 Scheduler::minimumLastAge(std::size_t n) {
    return static_cast<i64>((n + 1) / 2); // ceil(N/2)
}

i64 Scheduler::minimumSecondAge(std::size_t n) {
    return static_cast<i64>((5 * n + 3) / 4); // ceil(5N/4)
}

i64 Scheduler::eligibleAt(std::size_t i) const {
    return std::max(songs[i].last + minimumLastAge(songs.size()),
                    songs[i].second + minimumSecondAge(songs.size()));
}

void Scheduler::rebuild() { // Called when N changes: O(N).
    std::vector<Event> events;
    events.reserve(songs.size());
    active.assign(songs.size(), false);
    for (std::size_t i = 0; i < songs.size(); ++i) {
        const i64 when = eligibleAt(i);
        if (when <= clock) {
            active[i] = true;
        } else {
            events.push_back({when, i});
        }
    }
    pending = decltype(pending)(std::greater<Event>{}, std::move(events));
    tree.rebuild(songs, active);
    if (songs.empty()) loopNext = 0;
    else loopNext %= songs.size();
}

void Scheduler::activateDue() {
    while (!pending.empty() && pending.top().when <= clock) {
        const std::size_t i = pending.top().index;
        pending.pop();
        if (!active[i] && eligibleAt(i) <= clock) {
            active[i] = true;
            tree.update(i, songs[i], true);
        }
    }
}

u128 Scheduler::uniformBelow(u128 bound) {
    // Rejection sampling avoids modulo bias, even for huge total weights.
    const u128 threshold = (u128(0) - bound) % bound;
    for (;;) {
        const u128 x = (u128(rng()) << 64) | rng();
        if (x >= threshold) return x % bound;
    }
}

std::size_t Scheduler::size() const { return songs.size(); }

void Scheduler::setStoppedTrack(const std::string &path) { resumePath = path; }

i64 Scheduler::playbackClock() const { return clock; }

bool Scheduler::isShuffling() const { return shuffle; }

std::vector<double> Scheduler::nextChances() const {
    std::vector<double> chances(songs.size(), 0.0);
    if (songs.empty()) return chances;
    if (!shuffle || songs.size() < 5) {
        chances[loopNext] = 1.0;
        return chances;
    }
    const i64 forcedAge = 2 * static_cast<i64>(songs.size()) + 1;
    std::size_t forcedCount = 0;
    for (const Song &song : songs)
        if (clock - song.last >= forcedAge) ++forcedCount;
    if (forcedCount > 0) {
        const double chance = 1.0 / static_cast<double>(forcedCount);
        for (std::size_t i = 0; i < songs.size(); ++i)
            if (clock - songs[i].last >= forcedAge) chances[i] = chance;
        return chances;
    }
    long double total = 0;
    for (std::size_t i = 0; i < songs.size(); ++i) {
        if (eligibleAt(i) > clock) continue;
        const long double age = clock - songs[i].last;
        chances[i] = static_cast<double>(weightMode == ShuffleWeight::Quadratic
            ? age * age : age * std::sqrt(age));
        total += chances[i];
    }
    if (total > 0)
        for (double &chance : chances) chance /= total;
    return chances;
}

void Scheduler::setShuffle(bool enabled) { shuffle = enabled; }

void Scheduler::add(const std::string &path) {
    const i64 n = static_cast<i64>(songs.size() + 1);
    // Age N and 2N, without changing existing songs' historical ages.
    songs.push_back({path, clock - n, clock - 2 * n});
    rebuild();
}

void Scheduler::addMany(const std::vector<std::string> &paths) {
    const i64 n = static_cast<i64>(songs.size() + paths.size());
    for (const auto &path : paths) {
        songs.push_back({path, clock - n, clock - 2 * n});
    }
    rebuild();
}

bool Scheduler::remove(std::size_t index) {
    if (index >= songs.size()) return false;
    if (songs[index].path == resumePath) resumePath.clear();
    songs.erase(songs.begin() + index);
    if (index < loopNext && loopNext > 0) --loopNext;
    rebuild();
    return true;
}

bool Scheduler::moveTrack(std::size_t from, std::size_t to) {
    if (from >= songs.size() || to >= songs.size() || from == to) return false;
    // Follow the new order after the last scheduled track, even while
    // Previous is previewing another song. Before any plays, start at row 0.
    const std::string anchor = songs[(loopNext + songs.size() - 1) % songs.size()].path;
    Song moved = std::move(songs[from]);
    songs.erase(songs.begin() + from);
    songs.insert(songs.begin() + to, std::move(moved));
    loopNext = 0;
    if (clock > 0) {
        for (std::size_t i = 0; i < songs.size(); ++i)
            if (songs[i].path == anchor) loopNext = (i + 1) % songs.size();
    }
    rebuild();
    return true;
}

std::size_t Scheduler::next() {
    if (songs.empty()) throw std::runtime_error("Playlist is empty");
    activateDue();
    std::size_t index;
    const i64 n = static_cast<i64>(songs.size());
    if (!shuffle || n < 5) {
        index = loopNext;
    } else {
        const i64 forcedAge = 2 * n + 1;
        std::size_t forcedCount = 0;
        for (const Song &song : songs)
            if (clock - song.last >= forcedAge) ++forcedCount;
        if (forcedCount > 0) {
            std::size_t choice = static_cast<std::size_t>(uniformBelow(forcedCount));
            for (std::size_t i = 0; i < songs.size(); ++i) {
                if (clock - songs[i].last < forcedAge) continue;
                if (choice == 0) {
                    index = i;
                    break;
                }
                --choice;
            }
        } else {
            const i128 weight = tree.totalWeight(clock);
            if (weight <= 0) {
                throw std::logic_error("No eligible song: invalid scheduler state");
            }
            if (weightMode == ShuffleWeight::Quadratic) {
                // Original age-squared sampling, unchanged.
                index = tree.sample(clock, uniformBelow(static_cast<u128>(weight)));
            } else {
                // Propose with age^2, accept with sqrt(minAge/age).
                // Their product is proportional to age^1.5. Rejected proposals
                // never advance the clock or modify history/eligibility.
                // The forced-track check above bounds integer age <= 2N, so acceptance
                // is at least 1/2: expected O(log N), not worst-case.
                for (;;) {
                    index = tree.sample(clock, uniformBelow(static_cast<u128>(weight)));
                    const long double age = clock - songs[index].last;
                    const long double acceptance = std::sqrt(minimumLastAge(songs.size()) / age);
                    if (std::generate_canonical<long double, 64>(rng) < acceptance) break;
                }
            }
        }
    }
    loopNext = (index + 1) % songs.size();

    // Other tracks automatically age by one when the clock advances.
    const i64 previousLast = songs[index].last;
    ++clock;
    songs[index].secondInitial = songs[index].lastInitial;
    songs[index].lastInitial = false;
    songs[index].second = previousLast;
    songs[index].last = clock;
    active[index] = false;
    tree.update(index, songs[index], false);
    pending.push({eligibleAt(index), index});
    return index;
}

void Scheduler::print() const {
    std::cout << "Mode: " << (shuffle ? "shuffle" : "loop")
              << (songs.size() < 5 ? " (sequential fallback: N < 5)" : "")
              << " | N=" << songs.size() << '\n';
    for (std::size_t i = 0; i < songs.size(); ++i) {
        std::cout << i << "  L=" << clock - songs[i].last
                  << "  S=" << clock - songs[i].second
                  << "  " << songs[i].path << '\n';
    }
}
