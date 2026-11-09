# PC category navigation, 2026-11-09

## Cause and correction

The native Windows review reproduced an iPod track list under a PC category
heading. The two surfaces share a track model. `openLibraryCategory()` returned
early whenever that model held a device snapshot, even if a PC snapshot had
already been loaded. Without a PC index, the PC empty-state check also counted
the device's rows and therefore exposed them instead of the empty PC view.

PC navigation now selects the retained host source explicitly. It does not rely
on `currentChanged` from a hidden tree: selecting an already remembered index
does not emit that signal. Without a host source, the PC page shows its genuine
empty state. Its selection-based commands cannot fall back to an invisible
device selection. The iPod remains available through its own navigation.

## Verification

- Added a regression that failed before the correction with: "A PC category
  without a PC index displays the iPod's rows under a new heading".
- Covered 12 repeated movie/podcast/music/audiobook navigation cycles, including
  a podcast pick before the movie query finishes, plus repeated returns from a
  device source to the retained PC source.
- Verified that the empty PC page does not offer deletion of a hidden device
  selection.
- Updated the existing PC-command test to open the actual PC source through its
  navigation rather than merely displaying the shared model's PC page.
- All nine selected desktop, sidebar, playlist, playback-journal and DE/EN layout
  suites passed. Layout checks reported zero findings.
- No transfers, media removals or device-database writes were performed during
  the live Windows diagnosis. Automated checks used temporary fixture data.
