# VLC Music Shuffler

A C++17 desktop music player built with Qt Widgets and libVLC. It keeps a
folder-specific playlist and playback history, supports sequential and weighted
shuffle playback, and follows the desktop's light/dark theme.

## Build and run

Requirements: a C++17 compiler supporting `__int128` (GCC or Clang), CMake 3.16+,
pkg-config, Qt 6 Widgets (preferred) or Qt 5 Widgets, and libVLC headers/libraries
plus VLC runtime plugins. The development libraries alone are insufficient:
`libvlc_new()` can fail if the runtime plugins are missing.

Typical Fedora installation:

```bash
sudo dnf install gcc-c++ cmake pkgconf-pkg-config qt6-qtbase-devel vlc-devel vlc
```

Package availability depends on your configured repositories.

From the project directory:

```bash
cmake -S . -B build
cmake --build build -j2
./build/vlc_shuffler /path/to/music
```

Choose a shuffle exponent with an optional selector:

```bash
./build/vlc_shuffler /path/to/music s    # age^1.5 (rejection sampler)
./build/vlc_shuffler /path/to/music q    # age^2 (original algorithm)
```

The selector can also precede the folder: `./build/vlc_shuffler s /path/to/music`
An explicit s or q starts in Shuffle mode, overriding the saved Loop/Shuffle mode.
The saved Stop track still plays first without changing counters. With fewer
than five tracks, the sequential fallback still applies.

Without a selector, the exponent is 1.5 and the saved Loop/Shuffle mode is used.
The exponent is a launch option, not persisted in history: pass q each time you
want the original exponent 2. Existing playlist/history files work with either algorithm. Use ./s or
./q to disambiguate folders literally named s or q when supplying a selector.
Supply one music-folder argument and at most one selector. Quote paths containing spaces.
The executable name contains an underscore. Playback starts automatically.

Tests:

```bash
ctest --test-dir build --output-on-failure
```

Tests use an offscreen Qt window and temporary files. They check history,
reordering, shuffle eligibility, transport/stop behavior, theme changes, and
black/white media icons. Playback tests use generated silent WAV files and VLC's
dummy audio output, so they do not require a sound server.
To omit the test executable, configure with `-DBUILD_TESTING=OFF`.

## Playlist and files

On first launch, the program recursively discovers MP3 and MP4 files, sorts their
absolute paths, removes duplicates, and creates `playlist.m3u` in the music folder.
On later launches it reads that file instead of rescanning. Missing files are
skipped. Relative M3U entries resolve against the playlist's folder; saved entries
are absolute paths. Add files through the button after the first scan.

Drag a row above/below another row, or to the bottom, to reorder. This immediately
saves `playlist.m3u`. Histories move with their tracks; reordering does not count as
a play. Loop playback follows the new order after the last scheduled track.
Add files rejects duplicate paths. Remove selected removes the playlist entry,
not the media file. Removing the currently playing track advances playback.

The folder also contains `.vlc-shuffler-history.json` (normally hidden). It stores:

- `version`: format version (currently 1).
- `clock`: number of scheduler selections.
- `songs`: absolute path, last and second playback counters, and initial-age flags.
- `nextPath`: next sequential track.
- `shuffle`: the selected playback mode.
- `resumePath`: the track explicitly saved by Stop, or an empty string.

64-bit counters are strings in JSON to avoid numeric precision loss. History is
matched by path, not row number, so playlist edits do not mix up track histories.
New tracks get initial ages, and missing playlist entries are not restored.
QSaveFile writes each file atomically. Playlist and history are separate files,
not a single transaction. History saves after selections, edits, mode changes,
Stop, and normal window closing. Read/parse failures are reported rather than
silently replacing history. The music folder must be writable.

Existing playlists and histories remain compatible with the modular version.
Older histories without initial-age flags infer those flags from counters <= 0.
Moving/renaming files or moving the whole music folder requires updating absolute
paths in the playlist/history. Avoid running two instances on the same folder:
there is no locking or coordination between instances.

## Controls

**Play/Pause:** pause or continue playback. After Stop closes the app, the next
launch restarts the saved song without recording another scheduler selection.

**Next:** select the next track through the scheduler and update the play counters.
Natural track completion also selects the next track unless Stop after this is on.

**Previous:** toggle between the current track and the one played immediately before
it. Each toggle starts that track from the beginning. It does not advance the
clock or change last/second counters. This two-track navigation is session-only;
it is not an unlimited back history. Previous is disabled until available.

**Seek slider:** move within the current track. It shows elapsed/total time and is
disabled until VLC reports a known duration and seek support. Dragging previews
the destination; releasing seeks. Seeking does not change counters.

**Volume:** 0-100%, applied through libVLC. It starts at 100% each launch.

**Stop after this:** toggle on to close the application when this song ends. Toggle
again to cancel. Starting another song or pressing Stop clears this option.
Normal close handling saves history before exiting.

**Stop (red button):** stop immediately, save history, and close the app. The audible track (including a
Previous preview) becomes the startup override. On the next launch it plays from
the beginning, ahead of any loop/shuffle choice, without incrementing counters.
Successful restart consumes the override. Explicit Next chooses a new track and
clears it; removing that track also clears it. Playback position is not persisted.

The window's top-right close button behaves exactly like Stop, including while
paused or while Stop after this is enabled. Both save the current song for replay.
Only automatic closing after natural completion leaves the finished song without
a replay override.

## Ages, colors, and shuffling

The clock measures selections, not wall-clock seconds or completed songs.
Each track stores last (most recent selection counter) and second (the selection
before that). The table shows `clock-last` and `clock-second`: plays elapsed. Hover
an age to see its stored counter; hover a track to see its next-pick probability.

For a batch of new tracks, with N total tracks after addition, initial ages are
N and 2N. These artificial starting ages allow new tracks to participate without
pretending they have actually played. Initial-age cells are gray until replaced
by real selection history (second can remain initial after the first selection).

Track colors describe the next selection:

- **Red**: zero probability of being picked next.
- **Yellow to green**: increasing probability relative to the most likely track.
- **Gray age cells**: initial values, overriding that cell's probability color.

The legend and colors adapt to light/dark mode. In Loop mode, or with fewer than
five tracks, only the next sequential track has a nonzero chance.

For shuffle with N >= 5, a track is eligible when both:

```text
clock - last   >= ceil(N / 2)
clock - second >= ceil(5N / 4)
```

Eligible tracks have weight `(clock-last)^p`, where p is 1.5 for s (the default), or
2 for q. Sampling is proportional to weight. The status bar shows the exponent;
tooltip probabilities and colors use the selected exponent.
When one or more tracks reach a last age of `2N+1`, only those tracks are eligible
for the next selection, with equal probability. `nextChances()` includes this
override, so tooltips and colors describe the actual next-pick distribution.

On selection, clock increases by one, previous last becomes second, and last
becomes the new clock. A segment tree stores count, sum(last), and sum(last^2),
allowing total weight at clock t to be computed as:

```text
count*t*t - 2*t*sum(last) + sum(last^2)
```

A priority queue activates tracks when they become eligible. The tree supports
weighted selection and updates without individually ageing every track.
Reordering, adding/removing tracks, and loading history rebuild derived state.
For q, the original quadratic tree sampler is unchanged. For s, it proposes a
track with the same quadratic sampler and accepts it with probability:

```text
sqrt(ceil(N/2) / (clock-last))
```

A rejected proposal simply retries, without changing counters or eligibility.
The accepted distribution is proportional to `age^2 / sqrt(age) = age^1.5`.
This uses floating-point square roots/random thresholds, with normal numerical
rounding; it does not approximate the exponent using buckets or polynomials.

The forced-oldest check runs BEFORE sampling in both modes. Otherwise, eligible
ages are at least `ceil(N/2)` and at most 2N, so acceptance is at least 1/2.
The sampler needs at most 2 proposals on average. Thus s has
expected `O(log N)` weighted-selection cost, with no strict retry limit; q retains
its quadratic tree path. Eligibility activation is additional work, and the UI's
probability calculation and table refresh remain `O(N)`. Loop and small-playlist
fallbacks ignore the exponent. Stop restart and Previous bypass both samplers.

The random generator state is not persisted. Selection is recorded before VLC
starts the media; failed playback attempts can therefore already affect counters.

## System theme

There is no separate theme toggle: the application follows the desktop.
Qt 6.5+ uses QStyleHints colorScheme and listens for live changes. Qt 5 and older
Qt 6 fall back to the platform's application palette. If a desktop/Qt platform
plugin does not report theme changes, the application cannot infer them; use a
Qt platform theme integration that follows your desktop.

Qt's Fusion widget style provides consistent rendering with the system-selected
light/dark palette. The window, table, legend, and controls adapt together. Previous, Next,
Play, and Pause icons are drawn as monochrome shapes: black in light mode, white
in dark mode, with tooltips and accessible names. Play/Pause changes its icon with
playback state. There are no external image assets or additional theme packages.

## Source layout and manual changes

### [main.cpp](main.cpp)

QApplication setup, folder argument validation, initial playlist load/creation,
top-level error dialogs, and startup of PlayerWindow.

### [command_line.h](command_line.h) / [command_line.cpp](command_line.cpp)

Parses the folder and optional s/q selector, validates arguments, and supplies
launch options. Explicit selection enables Shuffle; no selection preserves
the saved Loop/Shuffle mode with exponent 1.5.

### [song.h](song.h)

Shared Song record, filesystem alias, and integer aliases. Initial-age flags
distinguish artificial values even when adding a track at a later clock.

### [segment_tree.h](segment_tree.h) / [segment_tree.cpp](segment_tree.cpp)

Weighted sampling tree, oldest-track lookup, and per-track tree updates.
This module has no Qt or VLC dependency.

### [scheduler.h](scheduler.h) / [scheduler.cpp](scheduler.cpp)

Scheduling state and algorithms, loop/shuffle, eligibility, add/remove/move,
counter updates, exponent selection (including rejection sampling for 1.5),
probability preview, and Stop override storage. This module
does not control audio. `next()` is the operation that records a selection.

### [history.cpp](history.cpp)

Definitions of Scheduler::saveHistory/loadHistory. JSON validation, atomic
writes, path matching, restoring counters/mode/next track/Stop override, and
rebuilding derived scheduler state. Kept separate from scheduling logic;
its public API is declared in scheduler.h.

### [playlist.h](playlist.h) / [playlist.cpp](playlist.cpp)

Media scanning, path validation, M3U parsing/deduplication, and atomic M3U writes.

### [playlist_table.h](playlist_table.h) / [playlist_table.cpp](playlist_table.cpp)

QTableWidget subclass for whole-row drag-and-drop. Passes track path and drop
insertion position to PlayerWindow. Custom dropping avoids cell overwrites or
source-cell deletion from the default table drag behavior. A custom delegate
outlines selected cells while preserving their history/eligibility colors.

### [player_window.h](player_window.h) / [player_window.cpp](player_window.cpp)

Widget construction and connections, VLC lifetime and playback, transport
controls, previous-track toggling, stop behaviors, saving triggers, table
refresh, and theme-change handling. A 250 ms timer polls VLC position/end state.
The optional constructor VLC arguments let tests select dummy audio output.
`playPath()` starts media without recording a selection; `startNext()` calls the
scheduler first. Keep Previous and Stop restart on the transport-only path.

### [theme.h](theme.h) / [theme.cpp](theme.cpp)

System theme detection, light/dark palettes, likelihood/initial-age colors, and
monochrome icon drawing. Change visual colors/icons here. `applyTheme()` in
PlayerWindow applies them and refreshes the table without changing history.

### [CMakeLists.txt](CMakeLists.txt)

Finds Qt/libVLC, builds shuffler_core from implementation modules, links the
vlc_shuffler executable, and registers the optional regression test.

### [tests/regression.cpp](tests/regression.cpp)

Temporary-file checks for persistence, reorder/history preservation, scheduler
probabilities, both exponent distributions, CLI options, corrupt history
rejection, transport/stop behavior, and
offscreen theme/icon behavior.

After editing a .cpp or .h, run `cmake --build build -j2` and then ctest. Headers
contain module interfaces; implementation belongs in the corresponding .cpp.
Add new implementation files to shuffler_core in CMakeLists.txt. Changing the
persistent schema requires backward-compatible reading or a version migration.

## Limitations and troubleshooting

Could not initialise libVLC: install the VLC runtime/plugins matching libvlc,
not only the development package. Inspect custom `VLC_PLUGIN_PATH`/library paths
if you have multiple VLC installations.

No sound: check the app volume, system audio output, and VLC decoder/audio plugins.
Theme mismatch: check the Qt desktop platform integration (see SYSTEM THEME).
Save failed: check folder permissions and available space.
Invalid playback history: repair or back up and remove only the history JSON to
reset ages/mode/override. Removing `playlist.m3u` instead causes a fresh scan and
loses your saved playlist ordering. Never delete your media to reset the app.

The project targets desktop Linux with GCC/Clang. `__int128` is not portable to
all C++ compilers. Native audio and desktop theme integration still need testing
on the desktop; offscreen tests cannot verify audible output.
