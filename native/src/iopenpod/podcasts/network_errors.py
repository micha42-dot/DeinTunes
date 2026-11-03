"""Friendly podcast network error descriptions."""

from __future__ import annotations

from dataclasses import dataclass

import requests


@dataclass(frozen=True)
class PodcastErrorInfo:
    title: str
    message: str
    code: str = ""


class PodcastNetworkError(RuntimeError):
    """Network failure with a user-facing title/message/code."""

    def __init__(self, info: PodcastErrorInfo):
        super().__init__(info.message)
        self.info = info


def describe_podcast_error(error: BaseException, *, action: str = "load podcasts") -> PodcastErrorInfo:
    """Return short, user-facing copy for podcast network/feed errors."""
    if isinstance(error, PodcastNetworkError):
        return error.info

    if getattr(error, "winerror", None) == 10013 or "WinError 10013" in str(error):
        return PodcastErrorInfo(
            title="Netzwerkzugriff wurde blockiert",
            message="Windows oder die Ausführungsumgebung blockiert die Verbindung. Bitte die Netzwerkfreigabe für DeinTunes bzw. Python in der Firewall oder Sandbox prüfen. Die Feedadresse muss deshalb nicht geändert werden.",
            code="WinError 10013",
        )

    if isinstance(error, requests.Timeout):
        return PodcastErrorInfo(
            title="Zeitüberschreitung bei der Verbindung",
            message="Der Podcastdienst antwortet nicht rechtzeitig. Bitte später erneut versuchen.",
        )

    if isinstance(error, requests.ConnectionError):
        return PodcastErrorInfo(
            title="Podcastdienst nicht erreichbar",
            message="DeinTunes konnte den Podcastdienst nicht erreichen. Bitte die Verbindung prüfen und erneut versuchen.",
        )

    if isinstance(error, requests.HTTPError):
        response = getattr(error, "response", None)
        status_code = getattr(response, "status_code", None)
        if isinstance(status_code, int):
            code = f"HTTP {status_code}"
            if 400 <= status_code < 500:
                return PodcastErrorInfo(
                    title="Podcastadresse nicht erreichbar",
                    message=(
                        "Der Podcastdienst hat die Anfrage abgelehnt oder die Feedadresse wurde geändert. "
                        "Der Fehlercode hilft bei der Einordnung."
                    ),
                    code=code,
                )
            if 500 <= status_code < 600:
                return PodcastErrorInfo(
                    title="Fehler beim Podcastdienst",
                    message=(
                        "Der Server hat mit einem Fehler geantwortet. Bitte später erneut versuchen."
                    ),
                    code=code,
                )
            return PodcastErrorInfo(
                title="Anfrage beim Podcastdienst fehlgeschlagen",
                message="Der Fehlercode hilft bei der Einordnung.",
                code=code,
            )

    if isinstance(error, requests.RequestException):
        return PodcastErrorInfo(
            title="Podcastaktion fehlgeschlagen",
            message="DeinTunes konnte den Podcastdienst nicht erreichen. Bitte die Verbindung prüfen und erneut versuchen.",
        )

    if isinstance(error, ValueError):
        return PodcastErrorInfo(
            title="Feed konnte nicht gelesen werden",
            message="Die Antwort enthält keinen lesbaren Podcastfeed.",
        )

    return PodcastErrorInfo(
        title="Podcastaktion fehlgeschlagen",
        message=str(error) or "Beim Laden des Podcasts ist ein Fehler aufgetreten.",
    )


def podcast_network_error(error: BaseException, *, action: str = "load podcasts") -> PodcastNetworkError:
    return PodcastNetworkError(describe_podcast_error(error, action=action))
