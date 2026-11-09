# Structural desktop UI revision

The previous pass fixed clipping and inconsistent styling, but did not adequately
address the page composition. PC and device could both look selected; the content
toolbar repeated maintenance commands; the device summary resembled an oversized
centered card; playlist pages repeated headings and squeezed the actual table.
Passing layout tests did not establish that this was a well-composed interface.

## Changes

- One library heading row for the page/playlist title, Music view choice, creation
  command when relevant, and a bounded search field. Long page titles elide while
  retaining their full accessible text and tooltip.
- PC lists retain one title counter rather than repeating it in the global
  status bar. Device tables retain their existing global count.
- Rescan lives in File > Library; local tag editing is available in Edit and the
  existing track context menu. The permanently disabled toolbar buttons are gone.
- A visible New Playlist command is in the playlist page heading. The selected
  playlist is the title; the redundant Lists heading and repeated footer name are
  removed. Album/artist/genre navigation remains confined to Music.
- The PC sidebar is 224 logical pixels; the iPod sidebar is 256 plus the scrollbar
  allowance. Navigation rows have a 2-pixel gap. The device illustration, name and
  counts form a compact horizontal identity block above the storage/commands.
- Only the active source has a highlighted navigation row. Device navigation
  history remains stored while inactive. Clicking the remembered category from
  a PC page still activates it. State restoration marks a row without emitting a
  fresh navigation callback, preventing PC publication from reopening the device.
- Page titles are 14 pt, device name 11 pt, and section/storage headings quieter.
  Shared pane surfaces are slightly lighter in light mode and less blue in dark
  mode; dark body text is softened from pure white. Content uses thin separators.
- The smart editor opens more compactly for one rule and scrolls additional
  criteria. Root AND, nested OR, field/operator data, limits and persisted payloads
  are unchanged.
- Podcast rows retain a consistent cover gutter when artwork is unavailable. A
  cached neutral podcast symbol is rendered in that case; actual downloaded cover
  images continue to be used when present. This introduces no substitute data,
  download progress or media state.
- Podcast cards without notes use a compact 64-pixel row; cards with notes keep
  the two-line preview. Show, episode and metadata use distinct text weights.
  The page title identifies Latest/Downloaded/Unplayed presentations explicitly,
  in the active language.
- The podcast period filter shares the title row. The permanent Remove-from-iPod
  toolbar button is removed; the existing menu/context-menu/Delete-key removal
  paths and confirmation remain. Device podcast pages have no empty PC mode bar.

## Acceptance

Use the real Qt captures of PC playlists, device playlists, grouped/latest
podcasts, both themes and the smart editor to assess composition. Do not treat
zero geometry findings alone as a visual approval. Selection/reactivation and
state restoration need regression coverage; media, deletion and sync permissions
continue to use their existing guarded paths.

Verification completed with the pinned Qt/MinGW build: all eight affected suites
passed (window state/models, sidebar activation/history, smart editor, podcast
tree, podcast painting/interaction, sync policy, German and English geometry).
The layout dump reported zero findings. Actual Qt captures of PC/device playlists,
grouped/latest podcast rows and the smart editor were inspected in both themes.
The prior fixed-width and exact menu-list assertions were updated for the narrower
device pane and moved Rescan command; coverage now checks that the sidebar fits
its viewport instead of enforcing the old 306-pixel shell.

The final executable was copied to `build-Qt-Release/app/DeinTunes.exe` and verified
against the build with SHA-256. Final native Windows click acceptance is still
outstanding after the previously reported window-automation failure. No real iPod
sync or deletion was run as part of this review.
