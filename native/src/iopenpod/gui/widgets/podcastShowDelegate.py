"""Compact podcast source rows: artwork, title, publication date and badge."""
from datetime import date, datetime

from PyQt6.QtCore import QRect, Qt
from PyQt6.QtGui import QColor, QFont, QIcon, QPainter, QPalette
from PyQt6.QtWidgets import QApplication, QStyle, QStyledItemDelegate, QStyleOptionViewItem

from iopenpod.gui.styles import FONT_FAMILY, Metrics, paint_css
from iopenpod.infrastructure.i18n import tr

SHOW_ROLE = int(Qt.ItemDataRole.UserRole) + 31
DESCRIPTION_ROLE = int(Qt.ItemDataRole.UserRole) + 32


def publication_label(timestamp, today=None):
    if not timestamp:
        return tr("Datum unbekannt")
    try:
        published = datetime.fromtimestamp(float(timestamp)).date()
    except (ValueError, OverflowError, OSError):
        return tr("Datum unbekannt")
    days = ((today or date.today()) - published).days
    return tr({0: "Heute", 1: "Gestern", 2: "Vorgestern"}.get(days, published.strftime("%d.%m.%Y")))


class PodcastShowDelegate(QStyledItemDelegate):
    def paint(self, painter, option, index):
        show = index.data(SHOW_ROLE)
        description = index.data(DESCRIPTION_ROLE)
        if not show and not description:
            return super().paint(painter, option, index)
        opt = QStyleOptionViewItem(option)
        self.initStyleOption(opt, index)
        icon = QIcon(opt.icon)
        opt.text = ""
        opt.icon = QIcon()
        style = opt.widget.style() if opt.widget else QApplication.style()
        style.drawControl(QStyle.ControlElement.CE_ItemViewItem, opt, painter, opt.widget)
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        rect = option.rect.adjusted(6, 5, -8, -5)
        selected = bool(opt.state & QStyle.StateFlag.State_Selected)
        primary = opt.palette.color(QPalette.ColorRole.HighlightedText) if selected else QColor(paint_css("text.primary"))
        secondary = primary if selected else QColor(paint_css("text.secondary"))
        if not show:
            from iopenpod.podcasts.text import description_text

            description = description_text(description)
            icon.paint(painter, QRect(rect.left(), rect.center().y() - 16, 32, 32))
            left = rect.left() + (40 if not icon.isNull() else 0)
            width = max(0, rect.right() - left)
            painter.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD))
            painter.setPen(primary)
            painter.drawText(QRect(left, rect.top(), width, 22), Qt.AlignmentFlag.AlignVCenter,
                             painter.fontMetrics().elidedText(str(index.data() or ""), Qt.TextElideMode.ElideRight, width))
            painter.setFont(QFont(FONT_FAMILY, Metrics.FONT_SM))
            painter.setPen(secondary)
            painter.drawText(QRect(left, rect.top() + 25, width, 20), Qt.AlignmentFlag.AlignVCenter,
                             painter.fontMetrics().elidedText(" ".join(description.split()), Qt.TextElideMode.ElideRight, width))
            painter.restore()
            return
        icon.paint(painter, QRect(rect.left(), rect.center().y() - 20, 40, 40))
        left = rect.left() + 48
        count = show.get("count")
        badge_width = 0
        if count is not None and count > 0:
            painter.setFont(QFont(FONT_FAMILY, Metrics.FONT_XS, QFont.Weight.DemiBold))
            badge_width = max(20, painter.fontMetrics().horizontalAdvance(str(count)) + 10)
            badge = QRect(rect.right() - badge_width, rect.top() + 1, badge_width, 20)
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QColor(paint_css("control.primary.fill")))
            painter.drawRoundedRect(badge, 10, 10)
            painter.setPen(QColor(paint_css("control.primary.text")))
            painter.drawText(badge, Qt.AlignmentFlag.AlignCenter, str(count))
        width = max(0, rect.right() - left - (badge_width + 8 if badge_width else 0))
        painter.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD))
        painter.setPen(primary)
        title = painter.fontMetrics().elidedText(show["title"], Qt.TextElideMode.ElideRight, width)
        painter.drawText(QRect(left, rect.top(), width, 23), Qt.AlignmentFlag.AlignVCenter, title)
        painter.setFont(QFont(FONT_FAMILY, Metrics.FONT_SM))
        painter.setPen(secondary)
        painter.drawText(QRect(left, rect.top() + 24, rect.right() - left, 20), Qt.AlignmentFlag.AlignVCenter, publication_label(show.get("published")))
        if show.get("description"):
            from iopenpod.podcasts.text import description_text

            preview = " ".join(description_text(show["description"]).split())
            painter.drawText(QRect(left, rect.top() + 44, rect.right() - left, 18), Qt.AlignmentFlag.AlignVCenter,
                             painter.fontMetrics().elidedText(preview, Qt.TextElideMode.ElideRight, rect.right() - left))
        painter.restore()
