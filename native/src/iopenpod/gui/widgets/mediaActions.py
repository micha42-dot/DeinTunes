"""Selection actions shared by local and device media views."""

from pathlib import Path

from PyQt6.QtCore import QFile, Qt
from PyQt6.QtWidgets import QMessageBox

from iopenpod.infrastructure.i18n import tr


def confirm_delete(parent, names, location):
    if not names:
        return False
    label = f"„{names[0]}“" if len(names) == 1 else tr("{count} ausgewählte Einträge", count=len(names))
    box = QMessageBox(parent)
    box.setWindowTitle(tr('Löschen bestätigen'))
    box.setTextFormat(Qt.TextFormat.PlainText)
    box.setText(tr('Bist du sicher, dass du {v0} löschen willst?', v0=label))
    box.setInformativeText(tr(location))
    if len(names) > 1:
        box.setDetailedText("\n".join(names))
    yes = box.addButton(tr("Ja"), QMessageBox.ButtonRole.AcceptRole)
    no = box.addButton(tr("Nein"), QMessageBox.ButtonRole.RejectRole)
    box.setDefaultButton(no)
    box.setEscapeButton(no)
    box.exec()
    return box.clickedButton() is yes


def trash_files(parent, paths):
    failures, removed = [], set()
    for raw_path in dict.fromkeys(str(path) for path in paths):
        path = Path(raw_path)
        try:
            manager = getattr(parent.window(), "device_manager", None)
            device_path = getattr(manager, "device_path", None)
            if device_path and path.resolve().is_relative_to(Path(device_path).resolve()):
                raise ValueError("Diese Datei liegt auf dem iPod. Bitte über die Geräteansicht entfernen")
            if not path.is_file():
                raise ValueError("Datei fehlt oder ist kein regulärer Medieneintrag")
            result = QFile.moveToTrash(str(path))
            success = result[0] if isinstance(result, tuple) else result
            if not success:
                raise OSError("Konnte nicht in den Papierkorb verschoben werden")
            removed.add(raw_path)
        except (OSError, ValueError) as exc:
            failures.append(f"{path}: {exc}")
    if failures:
        QMessageBox.warning(parent, tr('Nicht gelöscht'), "\n".join(failures))
    return removed
