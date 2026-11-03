"""Localized presentation of an actual sync plan; engine contracts stay language-neutral."""
from iopenpod.gui.widgets.formatters import format_size
from iopenpod.infrastructure.i18n import tr


def sync_plan_summary(plan):
    rows = []
    for field, label, size_field in (
        ("to_add", "Titel hinzufügen", "planned_add_size"),
        ("to_remove", "Titel löschen", "planned_remove_size"),
        ("to_update_file", "Audiodateien ersetzen", "planned_add_size"),
        ("to_update_metadata", "Metadaten ändern", None),
        ("to_update_artwork", "Cover ändern", None),
        ("to_sync_playcount", "Hörstände aktualisieren", None),
        ("to_sync_rating", "Bewertungen aktualisieren", None),
        ("playlists_to_add", "Playlists hinzufügen", None),
        ("playlists_to_edit", "Playlists ersetzen/ändern", None),
        ("playlists_to_remove", "Playlists löschen", None),
        ("fingerprint_errors", "Dateien ohne Fingerabdruck", None),
        ("unresolved_collisions", "Nicht aufgelöste Fingerabdruckkonflikte", None),
        ("_integrity_removals", "Verwaiste Datenbankeinträge entfernen", None),
    ):
        items = getattr(plan, field)
        if items:
            suffix = f" ({format_size(sum(getattr(item, size_field) for item in items)) or '0 B'})" if size_field else ""
            rows.append(f"{tr(label)}: {len(items)}{suffix}")
    if plan.duplicates:
        rows.append(tr("Duplikatgruppen: {count}; zusätzliche Dateien übersprungen: {extra}", count=len(plan.duplicates), extra=plan.duplicate_count))
    if plan.rockbox_metadata_pass:
        rows.append(tr("Rockbox-Metadaten für {count} Titel schreiben", count=plan.total_ipod_tracks))
    if plan.photo_plan:
        for field, label in (("photos_to_add", "Fotos hinzufügen"), ("photos_to_remove", "Fotos löschen"),
                             ("photos_to_update", "Fotos ändern"), ("albums_to_add", "Fotoalben hinzufügen"),
                             ("albums_to_remove", "Fotoalben löschen"), ("album_membership_removes", "Fotoalbum-Zuordnungen entfernen")):
            items = getattr(plan.photo_plan, field, ())
            if items:
                rows.append(f"{tr(label)}: {len(items)}")
    if plan.integrity_report:
        for field, label in (("missing_files", "Datenbankeinträge ohne Datei"), ("stale_mappings", "Veraltete Zuordnungen bereinigen"),
                             ("orphan_files", "Verwaiste Dateien löschen")):
            items = getattr(plan.integrity_report, field, ())
            if items:
                rows.append(f"{tr(label)}: {len(items)}")
        if plan.integrity_report.mapping_rebuild_required:
            rows.append(tr("Beschädigte Zuordnungen sichern und neu aufbauen"))
    if not rows:
        return tr("Alles ist synchronisiert.")
    return tr("Sync-Vorschau: {matched} zugeordnet, {pc} auf dem PC, {ipod} auf dem iPod", matched=plan.matched_tracks, pc=plan.total_pc_tracks, ipod=plan.total_ipod_tracks) + "\n" + "\n".join(rows)
