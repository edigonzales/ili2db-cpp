# ili2db-cpp – technische Spezifikation

Status: **Implementierungsgrundlage / normative Architekturvorgabe**  
Stand: 2026-08-23

## Zweck

Dieses Dokumentpaket beschreibt die vorgeschlagene Implementierung eines neuen Repositorys **`ili2db-cpp`**. Das Projekt ist **kein 1:1-Port von Java ili2db**. Es übernimmt die fachlich notwendigen und für Interoperabilität relevanten Verhaltensweisen, ordnet sie aber in eine kleinere, testbare C++-Architektur ein.

Die Implementierungsreihenfolge ist absichtlich streng. Das grösste technische Risiko ist nicht PostgreSQL, SQLite oder XTF-I/O, sondern die deterministische Abbildung des INTERLIS-Objektraums in einen relationalen Raum und die verlustfreie Rückabbildung. Deshalb werden Datenbankzugriff und Transfer erst aufgebaut, wenn der Mapping-Kern mit isolierten Modellen nachweislich stabil ist.

## Festgelegte Ausgangslage

- Compiler: `edigonzales/ilic-fork`, C++17, IlisMeta-artiges kompiliertes Metamodell.
- Transfer-I/O: `edigonzales/iox-cpp`, XTF 2.3/2.4, IOM/Event-Modell und model-aware `IlicXtfReader`/`IlicXtfWriter`.
- Referenzimplementierung: `claeis/ili2db` 5.5.x.
- Initiale DB-Backends: PostgreSQL/PostGIS und GeoPackage/SQLite.
- Die Benutzerprogramme (`ili2pg`, später `ili2gpkg`) sind **native lokale Executables**. Für Entwicklung und PostgreSQL-Integrationstests läuft nur die PostgreSQL/PostGIS-Datenbank in Docker; das zu testende C++-Programm läuft auf dem Host und verbindet sich über einen veröffentlichten TCP-Port.
- INTERLIS 1 / ITF ist nicht Bestandteil des initialen Produkts.
- `ilivalidator` ist explizit nicht Bestandteil des Projekts.
- `interlis-language-tools` und `duckdb-interlis` dürfen durch die Arbeiten nicht zu Änderungen gezwungen werden.

## Dokumente

| Datei | Inhalt |
|---|---|
| [00-scope-and-principles.md](00-scope-and-principles.md) | Scope, Nicht-Ziele, Kompatibilitätsbegriff, Entwicklungsprinzipien |
| [01-upstream-analysis.md](01-upstream-analysis.md) | Analyse von Java ili2db, ehisqlgen, ilic-fork und iox-cpp und daraus abgeleitete Entscheide |
| [02-architecture.md](02-architecture.md) | Zielarchitektur, Module, Abhängigkeitsregeln, Datenflüsse |
| [03-object-relational-mapping.md](03-object-relational-mapping.md) | Fachliche Mapping-Spezifikation für INTERLIS-Konstrukte |
| [04-transfer-import-export.md](04-transfer-import-export.md) | XTF→DB und DB→XTF, IDs, Referenzen, Streaming, Reihenfolge |
| [05-database-backends.md](05-database-backends.md) | PostgreSQL/PostGIS, GeoPackage, Schema-IR, Geometrie |
| [06-implementation-phases.md](06-implementation-phases.md) | Verbindliche Phasen, Aufgaben und Exit-Kriterien |
| [07-test-and-compatibility-strategy.md](07-test-and-compatibility-strategy.md) | Testpyramide, Java-Oracle, Cross-Implementation-Tests, Mapping-Korpus |
| [08-class-and-api-specification.md](08-class-and-api-specification.md) | Klassen- und Methodenlevel der C++-API |
| [09-feature-matrix.md](09-feature-matrix.md) | Unterstützt / später / explizit nicht im Scope |
| [10-open-decisions-and-future-work.md](10-open-decisions-and-future-work.md) | Bewusst vertagte Entscheide und Ausbaupfade |
| [11-source-baseline.md](11-source-baseline.md) | Analysierte Upstream-Stände und Quellpfade |
| [12-local-cli-and-docker-development.md](12-local-cli-and-docker-development.md) | Lokale CLI-Ausführung, Docker-PostGIS, Dev-/Test-Workflow |
| [AGENTS.md](AGENTS.md) | Verbindliche Arbeitsanweisung für Coding-Agenten |

## Normative Begriffe

- **MUST**: darf bei der Implementierung nicht abgewichen werden, ausser die Spezifikation wird zuerst geändert.
- **SHOULD**: starke Empfehlung; Abweichungen müssen im PR begründet und getestet werden.
- **MAY**: optionale Ausgestaltung innerhalb der beschriebenen Architektur.
- **Supported profile**: genau der Funktionsumfang, für den Java↔C++-Interoperabilität versprochen und automatisiert getestet wird.

## Wichtigster Architekturentscheid

Der Kern ist eine reine Abbildung:

```text
MetaModelStore
    │
    ▼
ModelView
    │
    ▼
MappingPlanner
    │
    ▼
RelationalModel
```

`RelationalModel` ist die einzige fachliche Quelle für:

- DDL-Erzeugung,
- Persistierung von ili2db-Metadaten,
- XTF-Import,
- XTF-Export,
- Referenzauflösung,
- Vererbungs-Joins,
- Secondary Tables,
- Struktur- und Collection-Rekonstruktion.

Es darf **keine zweite, unabhängige Mapping-Logik** im Importer oder Exporter geben.

## Ziel des ersten produktiven Releases

Der erste produktive Release soll einen klar definierten INTERLIS-2-Teilbereich vollständig beherrschen:

1. Schema aus `.ili` für PostgreSQL/PostGIS oder GeoPackage anlegen.
2. XTF 2.3/2.4 streamend importieren.
3. Daten wieder als semantisch äquivalentes XTF exportieren.
4. Das Mapping über kompatible `T_ILI2DB_*`-Metadaten beschreiben.
5. Für den unterstützten Mapping-Profile mit Java ili2db interoperabel sein.
6. Keine Änderungen an bestehenden Downstream-Repositories erfordern.

Ein Release ist nicht fertig, wenn nur „einfache Modelle“ funktionieren. Er ist fertig, wenn der in `07-test-and-compatibility-strategy.md` definierte Korpus inklusive Vererbung, Structures, Collections, Rollen, Assoziationen und Geometrien auf beiden Backends grün ist.
