# 07 – Test- und Kompatibilitätsstrategie

## 1. Testphilosophie

Dieses Projekt steht und fällt mit Mapping-Korrektheit. Tests sind deshalb Teil der Spezifikation, nicht nachträgliche Qualitätssicherung.

Jedes neue Mappingfeature MUST drei Ebenen erhalten:

1. ModelView-/Unit-Test.
2. Mapping-Golden-Test.
3. End-to-End-Test, sobald die entsprechende Runtime-Phase existiert.

Für relevante Features kommt ein vierter Test hinzu:

4. Java-ili2db-Differentialtest.

## 2. Eigener Minimalmodell-Korpus

Die Tests sollen **eigene kleine Modelle** verwenden. Nicht die grosse Java-Testdatenbasis kopieren.

Gründe:

- jeder Test zeigt genau eine Semantik,
- Fehler sind lokalisierbar,
- Lizenz-/Clean-room-Grenze bleibt klar,
- erwartetes relationales Ergebnis kann bewusst dokumentiert werden.

Verzeichnis:

```text
test/cases/
  001_scalar_optional/
    model.ili
    input.xtf
    expected-model.json
    expected-mapping-postgres.json
    expected-mapping-gpkg.json
  ...
```

## 3. Verbindlicher Kernkorpus

Mindestens folgende Fälle sind anzulegen.

### A – primitive Typen

| ID | Test |
|---|---|
| 001 | mandatory/optional TEXT |
| 002 | begrenztes/unbegrenztes Textfeld |
| 003 | Boolean |
| 004 | Integer klein/gross |
| 005 | Decimal/Precision |
| 006 | Enumeration |
| 007 | formatted type lexikalisch |
| 008 | Date/Time/DateTime soweit erkannt |
| 009 | Blackbox XML |
| 010 | Blackbox Binary |

### B – Identität und Klassen

| ID | Test |
|---|---|
| 011 | Klasse ohne explizite OID |
| 012 | Text-OID |
| 013 | UUIDOID |
| 014 | abstract base + concrete subclass |
| 015 | concrete base + subclass |
| 016 | drei Vererbungsebenen |
| 017 | verzweigter Vererbungsbaum |
| 018 | polymorphe Tabelle mit `T_Type` |
| 019 | transientes Attribut wird nicht gemappt |

### C – Structures und Collections

| ID | Test |
|---|---|
| 020 | Structure 0..1 |
| 021 | Structure LIST 0..* |
| 022 | Structure BAG 0..* |
| 023 | verschachtelte Structure |
| 024 | Structure mit Vererbung |
| 025 | LIST OF TEXT Reihenfolge |
| 026 | BAG OF TEXT |
| 027 | LIST OF INTEGER |
| 028 | mehrere Collection-Attribute gleicher Klasse |

### D – Referenzen und Associations

| ID | Test |
|---|---|
| 029 | interne REFERENCE TO |
| 030 | Forward Reference |
| 031 | externe Reference |
| 032 | polymorphe Reference auf Basisklasse |
| 033 | normale 1:1 Association |
| 034 | 1:n Association |
| 035 | lightweight Association embedded |
| 036 | Association mit eigenem Attribut |
| 037 | ordered role |
| 038 | Aggregation |
| 039 | Composition |

### E – Geometry

| ID | Test |
|---|---|
| 040 | Coord 2D |
| 041 | Coord 3D |
| 042 | MultiCoord |
| 043 | Polyline straight |
| 044 | Polyline mit Arc → native Curve-Storage → verlustfreier XTF-Roundtrip |
| 045 | MultiPolyline |
| 046 | Surface |
| 047 | Surface mit Hole |
| 048 | Area |
| 049 | MultiSurface |
| 050 | MultiArea |
| 051 | zwei Geometry-Attribute in einer Klasse |
| 052 | Geometry in Structure |
| 053 | Default-CRS override |

### F – Transfercontainer

| ID | Test |
|---|---|
| 054 | ein Topic/ein Basket |
| 055 | zwei Baskets gleiches Topic |
| 056 | zwei Topics |
| 057 | explizites Dataset |
| 058 | Referenz innerhalb Basket |
| 059 | erlaubte externe Referenz über Basketgrenze |

### G – 2.4-spezifisch / Boundary

| ID | Test |
|---|---|
| 060 | 2.4 MultiValue Primitive |
| 061 | 2.4 Multi-Geometry |
| 062 | 2.4 ReferenceType |
| 063 | unsupported transferable View → klarer Fehler |
| 064 | unresolved generic CRS → klarer Fehler |
| 065 | unbekannte Mapping-Metadaten → fail closed |

Der Korpus darf wachsen, IDs werden nicht wiederverwendet.

## 4. Unit-Tests

### ModelView

Prüfen:

- FQN/ID.
- Class kind.
- base/subclasses.
- transfer property order.
- multiplicity.
- resolved type.
- transient.
- role strongness/embedded/external.
- geometry kind/dimension.
- OID.

### Naming

Prüfen:

- Normalisierung.
- Kollisionen.
- maximale Länge.
- gleiche Ausgabe unabhängig von Hashmap-Iteration.

### MappingValidator

Für jede Invariante mindestens ein negativer Unit-Test.

### Codecs

- primitive lexemes.
- UUID.
- WKB.
- GeoPackageBinary.

## 5. Golden Mapping Tests

`inspect-mapping --format canonical-json` ist der wichtigste schnelle Regressionstest.

Kanonisches JSON MUST:

- keine Pointer/Adressen enthalten.
- keine Buildpfade enthalten.
- stabile ID-/Objektreihenfolge haben.
- BackendCapabilities explizit enthalten.
- Profile-Version enthalten.

Golden-Update ist ein bewusster Review-Vorgang. Ein Agent darf Golden-Files nicht automatisch aktualisieren, nur damit Tests grün werden.

## 6. DDL Tests

Zwei Ebenen:

1. SQL-Golden für Lesbarkeit/Regression.
2. tatsächliche DB-Introspection als authoritative Test.

DDL-String-Unterschiede wie Whitespace oder Constraint-Reihenfolge dürfen nicht allein die Kompatibilität bestimmen.

## 7. Semantic XTF Canonicalizer

Bytevergleich von XTF ist ungeeignet.

Testhelper:

```cpp
class SemanticTransferCanonicalizer final {
public:
    CanonicalTransfer read(iox::Reader&);
};
```

`CanonicalTransfer` normalisiert:

- XML-formatting irrelevant.
- Attributreihenfolge gemäss Modell.
- BAG semantisch ungeordnet.
- LIST geordnet.
- Objects anhand Basket + TID/geeignetem stabilen Schlüssel.
- Geometry wird im Standardprofil strukturell/semantisch inklusive Kreisbögen verglichen. Numerische Toleranz für Stroking ist nur zulässig, wenn ein Test ausdrücklich ein späteres `Stroke`-Kompatibilitätsprofil aktiviert.

MUST NOT:

- echte Datenverluste weg-normalisieren.

## 8. Java ili2db als Oracle

### 8.1 Prinzip

Java ili2db wird als externe Referenz ausgeführt. C++-Code wird nicht aus Java-Implementierungsdetails kopiert.

Test-Harness:

```text
test/oracle/
  README.md
  run-java-ili2pg.sh
  run-java-ili2gpkg.sh
  normalize-schema.py oder C++ helper

docker/
  compose.yml              # verbindliche PostGIS-Dev-/Test-DB
  .env.example

test/integration/
  run-postgis-tests.sh     # startet/prüft Compose und führt lokale C++-Binary/ctest aus
```

### 8.2 Pinning

Oracle-Version und Commit werden fixiert. Upgrades des Oracles sind eigene PRs, weil sie Goldens verändern können.

Baseline dieser Spezifikation: `claeis/ili2db` Commit `ed9e7c20c9148b02d42e1846e2c5c555341aa257` (5.5.3 Entwicklungsstand).

### 8.3 Was verglichen wird

- Tabellen-/Spaltenzuordnung.
- `T_Id`/`T_Ili_Tid`/`T_Type`/Basket/Seq.
- Class/Attr name metadata.
- inheritance metadata.
- table/column property metadata für unterstützte Tags.
- Geometry type/dimension/SRID.
- semantischer XTF-Export.

### 8.4 Erlaubte Unterschiede

Nur dokumentierte Profile-Unterschiede, z.B. nicht implementierte Komfort-Indizes oder Kommentare, sofern sie keine Interoperabilität beeinträchtigen.

Jeder Unterschied erhält:

- Issue/Decision-ID,
- Begründung,
- Regressionstest.

## 9. Cross-Implementation-Matrix

Für ein Feature gilt Java-Kompatibilität erst als erreicht, wenn mindestens folgende Matrix grün ist:

| Schema/Import | Export | Erwartung |
|---|---|---|
| C++ | C++ | MUST |
| Java | C++ | MUST für supported Java profile |
| C++ | Java | MUST für supported Java profile |

Optional zusätzlich:

| Java Schema | C++ Import | C++ Export |
|---|---|---|
| MUST für priorisierte Fälle | MUST | MUST |

## 10. Downstream-Kompatibilität

### 10.1 Neues Repo

`ili2db-cpp` testet, dass es gegen die gepinnten Public APIs von ilic/iox baut.

### 10.2 Upstream-Änderungen

Falls später Änderungen an `ilic-fork` oder `iox-cpp` nötig sind, deren PR MUST zusätzlich zeigen:

- `duckdb-interlis` baut unverändert gegen Upstream HEAD.
- `interlis-language-tools` läuft unverändert gegen neues `@ilic/compiler-wasm`, falls ilic-WASM betroffen ist.

Diese Tests werden bevorzugt upstream ergänzt, nicht durch Änderungen in den Downstream-Repos.

## 11. DB Integration CI

PostgreSQL:

- Die kanonische PostgreSQL/PostGIS-Testinstanz ist **immer die gepinnte Docker-Compose-Instanz** aus dem Repository. Keine Abhängigkeit von einer zufällig lokal installierten PostgreSQL-Version.
- C++-Unit unter Test sowie `ili2pg` laufen auf dem Host; nur die DB läuft in Docker.
- Linux: Docker-Integration Pflicht pro PR ab Phase 5.
- macOS/Windows: Library-/Unit-Build Pflicht; Docker-Integration SHOULD ebenfalls laufen, darf bei Runner-Limitierungen zunächst nightly sein.
- Tests müssen die DB pro Suite/Shard isolieren (eigenes Schema oder eigene DB) und reproduzierbar aufräumen.
- Java-Oracle-`ili2pg` wird lokal als externer Prozess gestartet und verbindet sich für Cross-Implementation-Tests an dieselbe Docker-PostGIS-Instanz bzw. an eine sauber getrennte Test-DB derselben Instanz.

GeoPackage:

- SQLite/GPKG Integration auf allen Plattformen ab Phase 8, soweit CI stabil.

## 12. Sanitizer

Ab Phase 4:

- ASan/UBSan Linux.
- ASan macOS soweit unterstützt.
- keine falsche Erwartung an LeakSanitizer auf Plattformen, wo nicht verfügbar.

## 13. Fuzzing

Priorität:

1. GeoPackage geometry header decoder.
2. WKB→IOM decoder.
3. Legacy metadata parser/reader.

XTF-Fuzzing gehört primär zu `iox-cpp` und wird nicht dupliziert.

## 14. Performance Tests

Erst ab funktionaler Korrektheit.

Mindestens:

- 100k flache Objekte.
- 100k Objekte mit Referenzen.
- 10k komplexe Geometrien.
- viele kleine Structures/Collections.

Metriken:

- objects/s.
- DB roundtrips.
- Peak RSS.
- Statement cache hit rate.
- deferred ref count.

Kein Performance-Patch darf Mapping-Goldens ändern, ausser explizit fachlich beabsichtigt.

## 15. Realmodell-Smoke-Tests

Nach MVP-Korpus:

- ein CHBase-/MGDM-artiges Modell.
- ein modernes DMAV-Teilmodell bzw. ausgedünntes realistisches Modell.

Realmodelle ersetzen niemals die kleinen isolierten Tests.

## 16. Regression Policy

Jeder gefundene Bug erhält zuerst einen minimalen Reproducer im Testkorpus, dann den Fix.

Keine „nur Realmodell“-Regression ohne isolierten Fall, sofern technisch reproduzierbar.
