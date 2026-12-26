# DeinTunes Desktop (C++)

DeinTunes is a music and podcast library for Windows, developed by Michael
Förtsch in C++ with Qt 6. Its iPod support uses database definitions, device
models and artwork formats from John Gibbons' iOpenPod 1.68.1, among other
components. The [component origins](THIRD_PARTY.md#welche-teile-aus-iopenpod-stammen)
document the retained data, the C++ ports and DeinTunes' own additions.

The [C++ documentation](cpp/README.md) describes the core and the application.
The [desktop milestones](cpp/DESKTOP-PLAN.md) cover the ongoing development.

DeinTunes manages your PC library, podcast subscriptions and playlists without
an iPod. Under **File → Import iTunes Library…**, you can open a binary
`iTunes Library.itl` directly. DeinTunes imports stored file paths, playlist
order, podcast subscriptions and archived episodes. Smart iTunes playlists
are imported with their saved selection of tracks.

When you select an iPod, it appears on the right while your current view stays
open. Select a category on the right to see the iPod's contents. You can
transfer media manually or review and confirm a sync. During a transfer,
DeinTunes shows the current title and, when available, the artist or podcast.

To transfer several items, hold **Ctrl** to select individual tracks or
**Shift** to select a range. Right-click and choose **Transfer to the iPod…**,
or drag the selection to the appropriate iPod category on the right. For a
mixed playlist, the right-click action uses each item's own media type. Under
**Latest** and **Downloaded**, you can also select episodes from different
podcasts. To transfer entire podcasts, select several entries on the left and
choose **Send downloads from … shows to the iPod…** from the context menu.
Locally downloaded episodes are transferred. You can review the list before
confirming.

When you unsubscribe from a podcast, you can keep or delete its downloads.
Kept episodes remain playable under **Podcasts** with an **Unsubscribed**
label. Right-click the entry to **Remove from Library…** later, along with its
downloads.

If DeinTunes finds that a track or episode is already on the iPod, you can
choose **Overwrite** or **Skip**. Overwriting replaces the audio file while
keeping the existing entry's playlists, ratings and listening position.
Skipping leaves the entry as it is and continues with the next file. Pressing
Esc in the dialog also skips the match.

The built-in player plays local files. Select one or more tracks in the PC
library and choose **Play next** or **Play later** from the context menu. You
can switch views and add more tracks during playback. Open the queue under
**Controls → Play queue** or with the list icon in the player to reorder or remove
upcoming tracks, or double-click one to play it. Clearing the queue leaves the
current track playing. When you close DeinTunes, it saves the current track,
listening position and upcoming tracks. Press Play after restarting to resume.
Stop ends the queue. Missing files are skipped when moving forward or backward.

In the podcast view, you can mark several episodes as played or unplayed,
download them, or remove their downloads. Up to 20 episodes download in
parallel. Further episodes can be queued at any time and start in selection
order when a slot becomes available. The right-hand **Management** area shows
active and waiting downloads. Esc cancels the entire download run. The queue
lasts for the current session. If a download fails, the others continue.
**Retry failed downloads** retries the episodes that failed.

The private Qt/MinGW SDK is stored under `cpp/.cache/qt-sdk` and excluded from
Git. See [CONTRIBUTING.md](CONTRIBUTING.md) for contribution guidelines and
[GITHUB.md](GITHUB.md) for publication notes. DeinTunes was previously called
PodSync.

## Running on Windows

Download the **Windows-x64.zip** package from the
[latest release](https://github.com/micha42-dot/DeinTunes/releases/latest).
Extract the entire archive into a writable folder and run `DeinTunes.exe`.
The portable package includes Qt. Your library and settings live in
`runtime/native-state`. If you are upgrading, back up your existing folder
and keep its `runtime` directory.

## Building from source on Windows

1. Run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp_desktop.ps1 -Deploy`.
2. Open `Start-DeinTunes-CPP.vbs`. The launcher starts
   `cpp/build-Qt-Release/app/DeinTunes.exe` without a terminal.
3. `.venv` provides the build tools. See [CONTRIBUTING.md](CONTRIBUTING.md) for
   setup details.

Settings are stored in `runtime/native-state`. See [cpp/README.md](cpp/README.md)
for details. The Python reference is under `native/src/iopenpod`, and the tests
are under `cpp/tests` and `scripts`.

## Development

The Python reference is in `native/src/iopenpod`, and the C++ code is in
`cpp/`. Checks can be run with:

```powershell
.venv\Scripts\python.exe scripts/generate_cpp_fields.py --check
.venv\Scripts\python.exe scripts/generate_cpp_authoring.py --check
.venv\Scripts\python.exe scripts/check_cpp_reference.py --build-dir cpp/build-Qt-Release
.venv\Scripts\python.exe scripts/check_publication.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp_desktop.ps1
```

Python dependencies are listed in `cpp/requirements-desktop.txt`. The Qt SDK
is stored under `cpp/.cache/qt-sdk` and excluded from Git.

Tests do not modify an attached iPod. Testing on physical hardware is still
pending.
