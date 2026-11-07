# §101 — „Metadata exceeds device text budget“ beim Laden einer Folge

**Befund (Nutzermeldung).** Beim Laden einer Podcast-Folge auf den iPod erschien
„meta data exeeds device text budget“ und die Folge landete nicht auf dem Gerät. Die
Meldung stammt aus `strict_text()` in `media_addition.cpp`, also aus der Prüfung der
Metadaten, nicht aus dem Download.

**Ursache 1 (der eigentliche Fehler).** Der Port schreibt die kompletten Show-Notes als
MHOD 14 (`window.cpp: metadata.description = episode.description`). Der Codec kürzt einen
Text-MHOD auf das Budget der Referenz: 8192 UTF-16-Bytes (= 4096 Zeichen) für Kommentar,
Beschreibung und Lyrics, 4096 Bytes für alle anderen Texte, und verwirft dabei ein
hängendes Surrogat-Paar (`mhod_writer.py:74-124`). Podcast-Notes sind regelmäßig länger.
Die Prüfung verglich den Rückweg des geschriebenen MHOD aber mit dem **ungeschnittenen**
Text und warf deshalb ab — für jede Folge mit mehr als 4096 Zeichen Notes. Reproduktion:
ein Testfall mit 5000 Zeichen Beschreibung scheiterte mit genau dieser Meldung, bevor der
Fix eingebaut war.

**Ursache 2 (beim Fix gefunden).** `mhod_codec.cpp` sieht `Bytes` über
`using namespace detail;` — und `detail::Bytes` ist ein `std::span<const std::uint8_t>`.
Der neue Helfer `text_payload()` gab damit einen Span auf einen lokalen Vector zurück: der
Payload enthielt Heap-Reste (im Test: die ersten Bytes des eigenen Chunk-Headers), die
Prüfung schlug weiter fehl und der bestehende Golden-Test `mhod-codec-tests` meldete
„Text MHOD layout differs“. Ein `fprintf` auf `data.data()` und `output.data()` zeigte
denselben Zeiger — der Allokator hatte den freigegebenen Puffer für den Chunk
wiederverwendet.

**Umsetzung.**

- `mhod_codec.cpp`: das Klemmen samt Byte-Tausch liegt jetzt in `text_payload()`, das
  ausdrücklich `std::vector<std::uint8_t>` zurückgibt; `write_mhod_text()` und das neue
  `mhod_text_as_stored()` nutzen es. `mhod_codec.hpp` dokumentiert die Kürzung und die
  neue Funktion.
- `media_addition.cpp`: `strict_text()` vergleicht den Rückweg gegen
  `mhod_text_as_stored()`. Gekürzt werden darf nur, was von Natur aus lang ist —
  Kommentar (8), Lyrics (10), Beschreibung (14); dort ist die Kürzung der Normalfall
  (`mhod_writer.py:74-124`). Für Identitätstexte (Titel, Künstler, Album, Show-Name,
  Episode-ID …) bleibt es bei der Ablehnung, denn ein gekürzter Titel würde den Track auf
  dem iPod still umbenennen — genau das prüft `music-addition-and-identities` seit jeher
  mit „Silent title truncation accepted“. Die Prüfung aller Felder vor dem Schreiben
  (`require_encodable()`) testet nur den Codierer, nicht die Länge.
- `binary.hpp`: Hinweis am `Bytes`-Alias, dass produzierende Funktionen
  `std::vector<std::uint8_t>` zurückgeben müssen.

**Nachweis.**

- `media-addition-tests`, neuer Block „Long show notes: the reference clamps, it does not
  fail“: eine Beschreibung mit 5000 Zeichen landet mit 4096 Zeichen auf dem Gerät, die
  Kommentar-Kopie ebenso, ein Show-Name mit 3000 Zeichen wird abgelehnt (nicht gekürzt
  gespeichert), und ein Surrogat-Paar genau an der Schnittkante fällt vollständig weg
  (kein halbes Zeichen, gültiges UTF-8). Vor dem Fix scheiterte derselbe Block mit der
  Nutzermeldung.
- `mhod-codec-tests` wieder grün (Golden-Layout), `music-addition-and-identities` grün,
  `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde.

**Grenze.** Der iPod speichert pro Text-MHOD nicht mehr als 4096 Zeichen (8192 Bytes); die
Notes werden also gekürzt — genau wie in der Referenz und wie iTunes es tut. Die Datei auf
dem PC behält den vollen Text. Ein Titel über 2048 Zeichen wird ebenfalls gekürzt; das ist
das Budget, das die Referenz setzt.
