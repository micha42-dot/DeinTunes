# Playback, sync access and whole-window review

## Playback

The bottom player now controls actual per-player MCI volume. The Windows backend
opens MPEGVideo first (also for WAV), sets MCI_SETAUDIO_VOLUME before playback,
and retains the accepted requested level across pause, seek and reopen. Registered
format fallback remains possible, with the volume control disabled if that device
does not implement SETAUDIO. A fallback unable to honor a saved mute refuses to
play. No system mixer or endpoint volume is changed.

The percentage is saved atomically in the existing settings file. Dragging only
saves on release; keyboard and non-drag changes save immediately. Invalid stored
values fall back to 70; zero is a valid mute. Windows driver readback can quantize
intermediate levels (observed 700 becoming 707 on the 0–1000 backend scale).

The native regression uses an actual silent PCM WAV with a Unicode filename,
checks driver readback at mute/intermediate/full levels, and tests pause, seek,
stop, reopen and a missing file. The visible player remains hidden while idle.

## Sync settings and layout

Sync settings now bind to the retained device snapshot instead of the currently
displayed PC snapshot. Both the sidebar and iPod menu remain available on PC
pages when an iPod is loaded. Opening or cancelling settings does not navigate
away, run a sync or write device media. Policy remains stored on the host.

The PC Titles view no longer grows a redundant playlist navigation column when
playlists exist. That list belongs to the Playlists category. Album/artist/genre
navigation remains available within Music. Selecting an empty playlist retains
the navigator and New command instead of hiding the entire split. PC/device pages share content insets;
the extra inset around the PC toolbar is removed. The technical disclosure uses
a quiet text control; command buttons retain their shared bordered style.
Four-digit years have a font-aware width floor rather than being elided to
“20…”. Playlist lists share their enclosing pane's surface instead of leaving
dark inset rectangles. Sync settings use aligned labels, compact fields and a bounded folder list,
without the old explanatory paragraphs. The English smart editor says “Group”.

A native click check also found the missing PC-table double-click playback
connection. Both track tables now start only on a left-button double click.

## Whole-window measurements

`ui-performance` builds an isolated SQLite fixture containing 100,000 media rows
and a stored podcast catalogue of 25,000 episodes in 100 feeds. It opens the real
Window, switches actual category actions and themes, and monitors a 5 ms GUI
timer. It verifies that the expected 50,000 music rows and 25,000 latest episodes
are actually displayed, so an index refusal cannot masquerade as a fast load.
Short metadata-only file paths keep the fixture below the unchanged 64 MiB
production metadata budget. No media downloads or device operations are run.

Measured run after the layout changes, with no concurrent builds or CTest runs:

| Operation | Elapsed milliseconds | Longest GUI event gap, milliseconds |
|---|---:|---:|
| Open 100,000-row index | 3963 | 118 |
| Music | 105–129 | 38 |
| Movies | 67–114 | 40 |
| Audiobooks | 62–104 | 17 |
| Podcast series | 120–154 | 134 |
| Latest, all 25,000 episodes | 36–39 | 19 |
| Light/dark theme | 133–212 | 185 |

Window construction, including the stored podcast catalogue, took 1185 ms. Another
run took 5297 ms for index loading and 234–273 ms for theme switching; earlier
runs loaded the index in 2157–2308 ms. Host load and cache state affect these
measurements. These are local measurements, not hardware-independent timing
guarantees. The theme
batching change did **not** produce a convincing measurable speedup; do not claim
one. Menu theme choices now persist and the System option clears the previous
forced OS color scheme before resolving the current system preference.

Reports: `build-Qt-Release/ui-performance-before-theme.json`,
`build-Qt-Release/ui-performance-layout.json` and
`build-Qt-Release/ui-performance.json`. Temporary large fixture profiles are
removed after measurement. The benchmark is a developer tool, not a flaky timing
threshold in CTest.

## Verification

The desktop and affected test targets build with the pinned Qt/MinGW SDK.
All 15 selected suites passed: window state/models, sidebar, smart rules/editor/
selection, local playlists, playback journal, settings persistence, native Windows
MCI volume, podcast tree/painting, sync preview/policy and both language layout
gates. The window test opens both real sync-settings entry points from a PC page,
cancels the dialogs and verifies that the PC source/page did not change. It also
covers the empty-playlist navigation regression. The screenshot tool now includes
the actual sync dialog in its written geometry report before closing that report.
Light/dark review captures now use the real theme menu action; directly changing
only the stylesheet had left stale dark-theme icon colors in light screenshots.

Native Windows interaction in the isolated profile verified real WAV playback,
pause, the active 70-percent control and changing it to 52; the saved JSON also
contained 52. The subsequent final-window interaction could not be completed:
the automation helper repeatedly returned `foreground window did not report a
process id`, including after refreshing the selected window. No successful final
manual click acceptance is claimed. The exact owned test process was closed after
validating its executable and isolated-profile command line. Rendered light/dark
captures and automated interaction/painting tests remain available. No physical
iPod transfer, sync or deletion was performed.

After the final surface changes the seven affected UI suites passed again; after
the year-width and screenshot-theme-path corrections the window and both language
layout suites passed again. Both rendered themes were visually inspected,
including readable selected podcast cards and four-digit years. The layout dump
reported zero findings. The desktop executable was copied to
`build-Qt-Release/app/DeinTunes.exe` and verified with matching SHA-256 hashes.
