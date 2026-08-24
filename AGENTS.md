# AGENTS.md – Implementierungsanweisung für ili2db-cpp

## 1. Auftrag

Implementiere `ili2db-cpp` gemäss den Markdown-Spezifikationen in diesem Repository. Das Projekt ist ein neuer, eigenständiger C++17-Stack für INTERLIS-2-Objekt↔relationale Abbildung sowie XTF-Import/-Export für PostgreSQL/PostGIS und GeoPackage.

Es ist **kein** Auftrag, Java `ili2db` mechanisch nach C++ zu portieren.

## 2. Priorität der Dokumente

Bei Widersprüchen gilt folgende Reihenfolge:

1. `AGENTS.md`
2. `06-implementation-phases.md`
3. `03-object-relational-mapping.md`
4. `08-class-and-api-specification.md`
5. `02-architecture.md`
6. übrige Dokumente

Wenn ein echter fachlicher Widerspruch entdeckt wird, **nicht improvisieren**. Erstelle einen kleinen Design-Decision-Eintrag/Issue und passe zuerst die Spezifikation an.

## 3. Unverhandelbare Architekturregeln

### MUST

- C++17.
- `ilic-fork` und `iox-cpp` als Dependencies verwenden.
- Mapping-Core ohne DB-I/O.
- Import und Export konsumieren denselben `MappingCatalog`.
- jede Phase testbar und funktionsfähig abschliessen.
- Java ili2db nur als Verhaltens-Oracle verwenden.
- Unsupported Feature explizit ablehnen.
- bestehende Downstreams nicht verändern.

### MUST NOT

- Java-Klassen 1:1 kopieren.
- PostgreSQL/SQLite in `ili2db::mapping` inkludieren.
- XTF in `MappingPlanner` lesen.
- Arrays/JSON als Notlösung für noch nicht implementierte INTERLIS-Strukturen verwenden.
- einen Fehler durch Weglassen von Properties „lösen“.
- Golden-Files ohne fachliche Prüfung überschreiben.
- `ilic-fork`, `iox-cpp`, `duckdb-interlis` oder `interlis-language-tools` automatisch patchen.

## 4. Phasenregel

Arbeite **exakt** gemäss `06-implementation-phases.md`.

Vor Beginn einer Phase:

1. Exit-Kriterien der vorherigen Phase lesen.
2. komplette Test-Suite ausführen.
3. prüfen, dass keine TODOs aus der vorherigen Phase deren Exit-Kriterien verletzen.

Nach Abschluss einer Phase:

1. alle Tests grün.
2. `README`/Feature-Matrix aktualisieren.
3. `ctest --output-on-failure` grün.
4. CLI-Zwischenstand manuell per Smoke-Test ausführen.
5. erst dann nächste Phase starten.

## 5. Kleine PRs / Commits

Bevorzugt:

- ein klarer fachlicher Schritt pro PR.
- Tests im selben PR wie Implementierung.
- Refactoring separat, wenn es nicht trivial ist.

Nicht bevorzugt:

- ein PR „implement mapping“ mit 50 Klassen.
- gleichzeitig Mapping, PostgreSQL und CLI umbauen.

## 6. Test-first für Mappingfälle

Für jedes neue INTERLIS-Konstrukt:

1. minimales `.ili` schreiben.
2. falls Transfer relevant: minimales `.xtf` schreiben.
3. erwartete ModelView-/Mapping-Semantik festlegen.
4. Test zunächst rot sehen.
5. Implementierung ergänzen.
6. Java-Oracle-Vergleich hinzufügen, sobald die Phase dies vorsieht.

## 7. Umgang mit Java ili2db

Erlaubt:

- Quellcode lesen, um relevante Konzepte und Konfigurationen zu verstehen.
- Java ausführen und Schema/Metadaten/XTF beobachten.
- kleine eigene Reproducer gegen Java laufen lassen.

Nicht erwünscht:

- Methoden blockweise übersetzen.
- Java-Klassennamen als C++-Architektur übernehmen, wenn die Spezifikation andere Typen definiert.
- historisch gewachsene Sonderfälle ungeprüft übernehmen.

Frage immer:

> Ist dieses Java-Verhalten für den supported profile fachlich oder interoperabilitätsrelevant?

Wenn nein, nicht implementieren.

### Lokale Oracle-Umgebung (ab Phase 3)

- Build des Java-Bindists: JDK 8–11 (Gradle-5.4.1-Baseline der gepinnten
  Java-Version); Ausführung des Oracle-Harness: JDK 8–17.
- Kompatible JDKs lokal z. B. via SDKMAN (`sdk list java`) oder
  systemweit; Auswahl erfolgt über `JAVA_HOME` an die Harness-Skripte.
- Bindist-Bau (`./gradlew ili2pgBindist`) und `dist/`-Layout:
  `test/oracle/README.md`. Ohne installiertes `rst2html`:
  `./gradlew ili2pgBindist -x usrdoc`.
- Ein Oracle darf nicht kommentarlos übersprungen werden: fehlen lokal
  Voraussetzungen, muss dokumentiert sein, dass CI den Vergleich
  ausführt (Skip-Verhalten der Skripte, Exit 77).

## 8. Umgang mit ilic-fork

Initial wird `ilic-fork` nicht geändert.

Wenn eine benötigte Modellinformation scheinbar fehlt:

1. `MetaModelStore`/`MetaModel.h` gründlich prüfen.
2. `IlicModelIndex` prüfen.
3. prüfen, ob `ModelView` sie ableiten kann.
4. minimalen Modelltest schreiben, der das Defizit beweist.
5. erst dann eine **additive** Upstream-Erweiterung vorschlagen.

Jede vorgeschlagene ilic-Änderung muss bestehende C++- und WASM-APIs erhalten.

## 9. Umgang mit iox-cpp

Initial wird `iox-cpp` nicht geändert.

- IOM→WKB vorhandene API nutzen.
- WKB→IOM zunächst lokal in ili2db-cpp implementieren.
- GeoPackage Header niemals nach iox-cpp verschieben; das ist DB-Formatlogik.

Eine spätere additive Upstream-Extraktion des WKB-Decoders ist optional.

## 10. Downstream-Kompatibilität

Kein Code in:

- `duckdb-interlis`
- `interlis-language-tools`

Wenn Upstream-API geändert werden müsste, muss der neue Upstream-PR nachweisen, dass diese Downstreams unverändert weiter bauen/testen.

## 11. Mapping-Code

`MappingPlanner::plan()` soll orchestrieren; keine 1500-Zeilen-Gottklasse.

Interne Pass-Klassen/Funktionen dürfen verwendet werden:

```text
InheritancePlanningPass
ClassTablePlanningPass
PropertyPlanningPass
ReferencePlanningPass
GeometryPlanningPass
MetadataPlanningPass
```

Regeln:

- Passes arbeiten auf explizitem Builderzustand.
- nach Freeze keine Mutation.
- keine statischen globalen Caches.
- Reihenfolgen immer deterministisch.

## 12. Pointer- und Lifetime-Regeln

- Rohpointer auf ilic-Metamodell nur intern im ModelView-Impl als non-owning Index.
- Public Mapping-IR speichert IDs/Values.
- DB-native Handles in PImpl oder Backend-private Header.
- kein `shared_ptr`, nur weil Ownership unklar ist. Ownership zuerst klären.

## 13. Fehlerbehandlung

Fehler müssen Kontext tragen.

Schlecht:

```text
unsupported type
```

Gut:

```text
UnsupportedFeature: Model.Topic.Class.attr uses transferable VIEW-valued property; profile ili2db-smart2-v1 does not support it
```

DB-Fehler:

- ursprünglichen Driver-Text als cause/detail erhalten.
- Table/Column ergänzen.
- Passwörter/Connection secrets niemals loggen.

## 14. SQL-Regeln

- Werte nur über bind parameters.
- Identifier nur über Dialekt-Quoting.
- kein `SELECT *` im Export.
- Prepared Statements aus MappingCatalog generieren.
- SQL-Namen nie aus XTF-Tags direkt zusammensetzen.

## 14a. Lokale CLI und Docker-PostGIS

- `ili2pg` MUST als natives Host-Executable gebaut, installiert und direkt ausgeführt werden können.
- Für Entwicklung und Integrationstests läuft PostgreSQL/PostGIS über das im Repository gepinnte Docker-Compose-Setup.
- **Nicht** `ili2pg` in den Testcontainer packen, um Host-Packaging-/Runtime-Probleme zu verdecken.
- Integrationstests starten die DB reproduzierbar, warten auf Healthcheck und führen danach lokale `ctest`/`ili2pg`-Prozesse gegen den veröffentlichten Port aus.
- Java-Oracle-Prozesse laufen ebenfalls lokal und verwenden eine isolierte DB/dasselbe gepinnte PostGIS-Image.
- Unit-Tests des Mapping-/Codec-Kerns dürfen Docker nicht benötigen.

## 15. GeoPackage-Regeln

GeoPackage ist ein Standardformat.

- Implementierung gegen OGC-Spezifikation prüfen.
- nicht einfach Java `init.sql` kopieren.
- Geometry Header selbst sauber implementieren und testen.
- keine SpatiaLite-Pflicht.
- RTree erst nach vollständigem funktionalem Roundtrip.

## 16. Geometry-Regeln

MVP:

- lineare **und nicht-lineare** SQL/MM-/GeoPackage-WKB-Typen.
- INTERLIS-Kreisbögen **nicht stroken**, sondern verlustfrei erhalten.
- PostgreSQL: native `CIRCULARSTRING`/`COMPOUNDCURVE`/`CURVEPOLYGON`/`MULTICURVE`/`MULTISURFACE`.
- GeoPackage: standardisierte Non-Linear Geometry Types Extension inkl. `gpkg_extensions`-Registrierung.
- 2D/3D erhalten.
- SRID explizit.
- keine GEOS-Pflicht.

Ein `Stroke`-Modus ist später eine explizite Kompatibilitätsfunktion und darf nicht als Abkürzung für fehlenden Curve-Support implementiert werden. Bei nicht unterstützter Line Form: klarer Fehler. Nicht stillschweigend Liniensegmente verlieren.

## 17. Performance

Keine vorzeitige Optimierung.

Vor Optimierung:

1. Benchmark/Test reproduzierbar machen.
2. DB roundtrips messen.
3. Speicher messen.
4. Ursache identifizieren.

Erst dann Batch/Prefetch/Cache einführen.

Mapping-Korrektheit hat Vorrang.

## 18. Dokumentation von Abweichungen

Wenn C++ bewusst anders als Java arbeitet, ergänze einen Decision-Eintrag in `docs/decisions/`:

```text
ADR-00xx-title.md
```

Inhalt:

- Java-Verhalten.
- C++-Entscheid.
- Grund.
- Interoperabilitätsauswirkung.
- Testfälle.

Keine stille Abweichung.

## 19. Definition of Done pro Feature

Ein Feature ist fertig, wenn:

- Modelltest vorhanden.
- Unit-/Mapping-Test vorhanden.
- keine Layerverletzung.
- Fehlerfall getestet.
- bei Runtime-Phase End-to-End-Test vorhanden.
- bei Java-kompatiblem Feature Oracle-Test vorhanden.
- Dokumentation/Feature-Matrix aktualisiert.

## 20. Erste konkrete Aufgabe

Nach Repository-Erstellung **nicht** mit PostgreSQL beginnen.

Erste technische Feature-Reihenfolge:

```text
1. Dependency canary
2. Model IDs + ModelView
3. inspect-model
4. Mapping value types
5. Naming
6. flat scalar mapping
7. inspect-mapping
8. inheritance
9. structures/collections
10. references/associations
11. geometry
12. erst dann Schema/DB
```

Diese Reihenfolge ist verbindlich.
