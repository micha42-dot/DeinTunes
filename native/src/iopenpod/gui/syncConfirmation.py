"""Final, cancel-by-default confirmation of the actual selected native plan."""

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import QCheckBox, QMessageBox

from iopenpod.gui.syncSummary import sync_plan_summary
from iopenpod.infrastructure.i18n import tr


def destructive_actions(plan):
    counts = {
        "Titel löschen": len(plan.to_remove),
        "Audiodateien ersetzen": len(plan.to_update_file),
        "Playlists ersetzen/ändern": len(plan.playlists_to_edit),
        "Playlists löschen": len(plan.playlists_to_remove),
        "Verwaiste Datenbankeinträge entfernen": len(plan._integrity_removals),
    }
    if plan.integrity_report:
        counts["Verwaiste Dateien löschen"] = len(plan.integrity_report.orphan_files)
    if plan.photo_plan:
        for field, label in (("photos_to_remove", "Fotos löschen"),
                             ("photos_to_update", "Fotos ändern"),
                             ("albums_to_remove", "Fotoalben löschen"),
                             ("album_membership_removes", "Fotoalbum-Zuordnungen entfernen")):
            counts[label] = len(getattr(plan.photo_plan, field))
    return {label: count for label, count in counts.items() if count}


def confirm_sync(parent, plan, device_path):
    changes = destructive_actions(plan)
    dialog = QMessageBox(parent)
    dialog.setWindowTitle(tr('Übertragung auf den iPod bestätigen'))
    dialog.setTextFormat(Qt.TextFormat.PlainText)
    dialog.setIcon(QMessageBox.Icon.Warning if changes else QMessageBox.Icon.Question)
    dialog.setText(tr('Diesen Sync wirklich ausführen?\n\nZiel: {v0}', v0=device_path))
    details = sync_plan_summary(plan)
    if changes:
        details += "\n\n" + tr("Bestehende Inhalte betroffen:") + "\n" + "\n".join(
            f"{tr(label)}: {count}" for label, count in changes.items())
    dialog.setInformativeText(details)
    rows = []
    for field, label in (("to_add", "Hinzufügen"), ("to_remove", "Löschen"),
                         ("to_update_file", "Datei ersetzen"), ("to_update_metadata", "Metadaten ändern"),
                         ("to_update_artwork", "Cover ändern"), ("_integrity_removals", "Datenbankeintrag entfernen")):
        rows.extend(f"{tr(label)}: {item.display_label}" for item in getattr(plan, field))
    for field, label in (("playlists_to_add", "Playlist hinzufügen"), ("playlists_to_edit", "Playlist ändern"), ("playlists_to_remove", "Playlist löschen")):
        rows.extend(f"{tr(label)}: {item.get('Title') or item.get('title') or item.get('name') or item}" for item in getattr(plan, field))
    if rows:
        dialog.setDetailedText("\n".join(rows))
    cancel = dialog.addButton(tr("Abbrechen"), QMessageBox.ButtonRole.RejectRole)
    accept = dialog.addButton(tr("Jetzt übertragen"), QMessageBox.ButtonRole.AcceptRole)
    dialog.setDefaultButton(cancel)
    dialog.setEscapeButton(cancel)
    if changes:
        consent = QCheckBox(tr('Ich bestätige die oben aufgeführten Änderungen und Löschungen.'))
        dialog.setCheckBox(consent)
        accept.setEnabled(False)
        consent.toggled.connect(accept.setEnabled)
    dialog.exec()
    return dialog.clickedButton() is accept
