# Podcast and shared UI review, 2026-11-09

## Visible behavior

- German publication dates use `dd.MM.yyyy`; English dates use `d MMM yyyy`.
  Episode sorting compares the publication timestamp, not the displayed string.
  Track dates and smart-playlist date inputs also follow the UI language.
- Custom podcast and subscription rows share the stylesheet's opaque selection
  wash and foreground colors. Native focus colors no longer override their text,
  and the accent is painted only in the first column of a selected tree row.
- Selecting a card leaves its notes collapsed. Only the explicit `mehr` link
  expands them; its hit area is separate from the play/download action. Right
  clicks trigger neither action. Collapsed notes show two complete preview lines.
- Downloads use a cached high-DPI arrow/tray icon instead of the filled bubble.
  The existing ring still represents actual download progress. Expanded notes
  use their measured height rather than silently cutting the text at 420 pixels.
- The composite storage button measures its child layout, so changing themes
  cannot cut off the database meter. This failure was reproduced in a regression
  before the fix. Feed-poll progress text uses separate filled/unfilled colors.
- Title and metadata columns keep readable minimum widths; narrower views scroll
  instead of squeezing the primary title to a few characters. Technical helper
  paragraphs were removed from the settings/photo views. Sidebar numbers and
  tooltips now follow the selected language.

## Responsiveness

The podcast tree caches each show's filtered episode positions until its
catalogue/filter changes. `index`, `parent` and `rowCount` no longer rescan and
allocate the entire show's episode list. Grouped views defer the unused global
date sort. Collapsed card painting lays out at most 2,048 preview characters;
explicit expansion uses a bounded, content-aware height cache. A notes toggle
invalidates the affected delegate size instead of forcing an immediate full
view layout.

The Windows Release model test measured 100,000 index/rowCount pairs over 20,000
episodes in 3–5 ms. This is a model microbenchmark, not an application-wide
latency measurement.

## Validation

Built the desktop application, screenshot tool and affected test targets. All
11 selected suites passed: window state/models; sidebar; smart rules, editor and
selection; local playlists; playback journal; German and English layout gates;
podcast tree; and the new podcast UI interaction/painting suite. Layout gates
reported zero findings.

New checks cover chronological sorting across month boundaries, readable
selected text with an opposing native highlight palette, action hit areas,
right clicks, selection without expansion, column seams, cache invalidation and
storage-meter clipping after repeated theme changes. Rendered actual stylesheet
screenshots in both themes, including selected grouped and latest podcast rows.
Reviewed shared library, playlist, settings, sidebar and smart-editor layouts.

The isolated native test application started and exited normally, but its
window closed before the final interactive check; final visual verification
therefore uses the rendered widget captures and painting tests. No physical
iPod transfers or deletions were performed for this UI review.

Deployment: copy the final `build-Qt-Release/deintunes-desktop.exe` to
`build-Qt-Release/app/DeinTunes.exe` and verify identical SHA-256 hashes.
