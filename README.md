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

## Implementierungsstatus

Stand: 2026-08-25, **Phasen 0–8 abgeschlossen** (Repository, Build,
Dependency-Canary, `ModelView`/Modellinspektion, RelationalModel für
flache Klassen, vollständiger Mapping-Kern des smart2-v1-Profils,
Geometrie und CRS im Mapping-Core, Schema-IR/Metadaten-Writer und
PostgreSQL-Schemaerzeugung, PostgreSQL-Import, PostgreSQL-Export mit
erstem vollständigen Roundtrip, GeoPackage-Schema und -Import).
Phasenplan: `06-implementation-phases.md`.

### Phase 8 – GeoPackage Schema und Import

Umgesetzt (Profile-Entscheide:
`docs/decisions/ADR-0006-geopackage-runtime-phase8.md`):

- **`ili2db::gpkg`-Backend**: `SqliteConnection` (sqlite3-C-API, PImpl,
  Treiberfehler mit Originaltext), `GeoPackageDialect`
  (SQLite-DDL/-DML, `INTEGER PRIMARY KEY AUTOINCREMENT`, Decimal
  verlustfrei als TEXT), `GeoPackageInitializer` (GeoPackage-1.3-
  Container: application_id/user_version, gpkg_system-Tabellen,
  Fremddatei-Schutz), `GeoPackageCatalogWriter` (gpkg_contents/
  gpkg_geometry_columns/gpkg_spatial_ref_sys/gpkg_extensions),
  `GpkgGeometryBinder` (GeoPackageBinary-Blobs), `GpkgIdGenerator`
  (deterministischer Zähler über Tabellen-Maxima),
  `GpkgImportMetadataWriter`.
- **`GeometryValueBinder`-Interface** in der Transfer-Schicht:
  Backend-spezifisches Geometry-Binding (PostGIS-WKB vs.
  GeoPackageBinary) ohne Mapping-Sonderlogik in den Encodern.
- **Eine Geometriespalte pro Feature-Tabelle**: Secondary-Geometry-
  Tabellen (T_Id = PK+FK, 1:1) werden vom ObjectRowEncoder als eigene
  Zeilen geschrieben; der Import bleibt dieselbe Pipeline wie
  PostgreSQL.
- **Kurvengeometrie**: `gpkg_geometry_columns` mit erweiterten
  Typnamen (COMPOUNDCURVE …) + `gpkg_extensions`-Registrierung
  (`gpkg_geom_*`); der Arc-Roundtrip wurde mit GDAL/ogrinfo
  unabhängig verifiziert (Kontrollpunkt exakt erhalten).
- **`ili2gpkg create-schema` / `ili2gpkg import`** (--dbfile);
  `ili2gpkg export` scheitert geschlossen (Phase 9).
- Tests: `gpkg_import_test` (Container-Metadaten, Import,
  Referenzen, Structures/Collections, verlustfreier Arc-Roundtrip,
  verifyMapping), `run-gpkg-integration.sh` mit unabhängiger
  Python-sqlite3-Strukturvalidierung, ogrinfo-Container- und
  Kurvenvalidierung sowie Fremddatei-Schutz.

### Phase 7 – PostgreSQL Export und erster vollständiger Roundtrip

Umgesetzt (Profile-Entscheide:
`docs/decisions/ADR-0005-export-pipeline-phase7.md`):

- **Export-Pipeline**: `ClassReadPlanBuilder` (explizite
  Spaltenbindings, keine `SELECT *`, Chain-Joins über `t_id`,
  Geometrie via `ST_AsEWKB`), `ExportLookup` (SQL-ID→TID,
  Structure-/Collection-Zeilen nach `t_seq, t_id`, embedded
  Association-Zeilen), `ObjectAssembler` (Property-Mapping-Visitor:
  Skalare, Referenzen mit Cross-Basket-BID, rekursive Structures/
  Collections, Geometrien via WKB-Decoder, embedded Assoziationen),
  `ExportSession` (topologische Klassenreihenfolge, deterministische
  `t_id`-Ordnung).
- **Export ohne Mappingflags**: Modellinhalte aus
  `t_ili2db_model.content`, Re-Planning mit gespeicherten Settings,
  `MetadataRepository::verifyMapping` (Subset-Semantik, toleriert
  Zusatzzeilen fremder Werkzeuge).
- **`ili2pg export`** mit Dataset-Auswahl, XTF-2.3/2.4 (automatisch
  nach Modellversion) und Streaming-Ausgabe.
- **Metadaten-Layouts exakt nach gepinnter Java-Version korrigiert**
  (settings/trafo/classname/attrname/inheritance/model/table_prop/
  column_prop/basket — ADR-0005); DDL-Goldens regeneriert.
- **Java-Cross-Matrix grün** (B: Java create/import → C++ export →
  C++ re-import; C: C++ create/import → Java export → Java re-import;
  D: Java create → C++ import → C++ export) für das deklarierte
  Cross-Modell; Assoziationen wegen Toolchain-Konflikt ausgenommen
  (iox-Writer verlangt TIDs, Javas Validator verbietet sie dort;
  dokumentiert).
- Tests: `pg_roundtrip_test` (create+import+export+re-import mit
  semantischem DB-Zustandsvergleich inkl. Arc-Geometrie),
  CLI-Export-Roundtrip-Smoke, Cross-Tests in der Oracle-Suite.

### Phase 6 – PostgreSQL Import

Umgesetzt (Profile-Entscheide:
`docs/decisions/ADR-0004-import-pipeline-phase6.md`):

- **Import-Pipeline** (`ili2db::transfer`): `ImportSession`
  (Zustandsmaschine, eine Transaktion pro Transfer, Commit am Ende,
  Rollback bei Fehler), `EventImporter`, `ObjectRowEncoder`/
  `StructureRowEncoder`/`CollectionRowEncoder`/`AssociationRowEncoder`
  (rein, nur MappingCatalog), `ValueCodec` (strikte Booleans,
  Overflow-Prüfung, verlustfreie Decimals, UUID-Normalisierung,
  Base64-BLACKBOX), `IdentityMap` (Basket-gescopte TIDs, doppelte TID =
  Fehler), `DeferredReferenceQueue` (Forward-Refs: NULL-Insert +
  UPDATE-Patch, unaufgelöst = `ReferenceResolutionError`),
  `StatementCache` (ein Prepared Statement pro Tabelle),
  `GeometryBridge` (verlustfreies SQL/MM-WKB).
- **T_Id-Vergabe** über `nextval('t_ili2db_seq')`; Dataset/Basket über
  das `ImportMetadataWriter`-Interface (Metadata-Repository-Adapter im
  Postgres-Backend).
- **Reader-Vertrag** (`IlicXtfReader`): Klassen/Topics strikt,
  Properties lenient (eingebettete Assoziationsattribute sind für die
  Baseline keine Modell-Properties) — das Fail-Closed übernimmt der
  Encoder (unbekannte Attribute → `TransferError` mit XTF-Position).
  IOM-Shape-Adapter für die flachen Member-Listen der Baseline
  (0..1-Structures, Embedded-Assoziationen); Geometrie-Objekte bleiben
  opaque.
- **`ili2pg import`**: chunked Streaming (64-KB-Feed), Dataset-Option,
  Report mit Laufzeit/Zählern.
- **Mapping-Core-Korrektur**: Assoziationen mit eigenen Attributen
  erhalten immer eine eigene Tabelle (Java-Oracle verifiziert; der
  Planner embeddede sie zuvor und liess Attribute weg).
- Tests: ValueCodec-/Encoder-Unit-Tests; Integrationstest mit flachen
  Klassen, UUIDOID, smart2-Vererbung, Structures, Collections,
  internen/Forward-Referenzen, Referenz-Collections, Assoziationen
  (standalone, embedded leichtgewichtig, embedded mit Attributen) und
  Geometrien **inkl. verlustfreiem Arc-Roundtrip** (Kontrollpunkt
  bleibt exakt erhalten, `COMPOUNDCURVE`/SRID in `geometry_columns`);
  Rollback-Fall (doppelte TID); Streaming-Fall mit 20000 Objekten.

### Phase 5 – Schema-IR, Metadata-IR und PostgreSQL-Schemaerzeugung

Umgesetzt (Profile-Entscheide:
`docs/decisions/ADR-0003-postgres-schema-phase5.md`):

- **Schema-IR** (`ili2db::schema`): `Schema`/`Table`/`Column`/`DataType`
  (Boolean…Json, Geometry mit SQL/MM-Kind + Dimension + SRID),
  `PrimaryKey`/`ForeignKey`/`UniqueConstraint`/`Index`
  (`IndexKind::Spatial` vorbereitet), `Sequence`; `SchemaLowerer`
  senkt `RelationalModel` + `BackendCapabilities` ab, inklusive der
  `t_ili2db_*`-Tabellen des Compatibility-Sets und deterministischer
  topologischer Sortierung nach FK-Abhängigkeiten.
- **DB-Abstraktion** (`ili2db::db`): `Connection`/`Transaction`/
  `PreparedStatement`/`RowCursor`/`DbValue` (Null, bool, int32/64,
  double, decimal, string, uuid, bytes, date/time/timestamp, geometry).
- **PostgreSQL-Backend** (`ili2db::postgres`, libpq, PImpl — keine
  libpq-Typen in Public Headern): `PgConnection` (RAII, Rollback im
  Transaction-Dtor, Driver-Fehler mit Servertext als Detail),
  `PostgresDialect` (DDL mit PostGIS-Typmods inkl. curved SQL/MM,
  Java-kompatible geteilte `t_ili2db_seq` für `t_id`), PostGIS-Verfügbarkeitscheck (Extension-Create nur
  mit `--create-postgis-extension`), `PgSchemaInspector`
  (Katalog-Introspektion inkl. Geometry-Metadaten).
- **`MappingCatalog`**: persistierbare Runtime-Sicht
  (`fromRelationalModel`, Lookups, Properties in Tabellenketten-Reihenfolge,
  Fingerprint).
- **Metadata-Writer/Reader** (`ili2db::metadata`): SETTINGS
  (`ch.interlis.ili2db.cpp.*`), CLASSNAME, ATTRNAME, INHERITANCE,
  TABLE_PROP (`ch.ehi.ili2db.tableKind`), MODEL (Name, INTERLIS-Version,
  Inhalt); Reader für das gespeicherte Set — **Metadaten direkt nach
  Create wieder lesbar**.
- **`ili2pg create-schema`** (`--schemaimport`-Alias): Modell
  kompilieren → planen → absenken → **eine Transaktion** (Schema,
  DDL, Metadaten); läuft als natives Host-Executable gegen die
  Docker-PostGIS-Instanz (nur die DB im Container).
- Tests: Schema-Lowerer-/MappingCatalog-Unit-Tests, DDL-Goldens
  (`expected-ddl-postgres.sql`), PostgreSQL-Integrationstest
  (Create → Introspektion → Metadaten-Read-Back → Fehlerfall), CLI-
  Smoke inkl. Verbindungsfehler-Pfad; Java-Oracle-Vergleich der
  **erzeugten** Schemata (Mini-Fall 300, Subset-Regel für
  Metadaten-Tabellen).

### Phase 4 – Geometrie und CRS im Mapping-Core

Umgesetzt (Profile-Entscheide:
`docs/decisions/ADR-0002-geometry-crs-profile.md`):

- `GeometryMapping`/`GeometryColumnSpec` mit SQL/MM-Storage-Kinds
  (Point…MultiSurface); Coord/MultiCoord, Polyline/MultiPolyline,
  Surface/Area/MultiSurface/MultiArea, 2D/3D; Entscheidung
  linear/curved anhand der erlaubten Line-Forms (`hasArcs`) —
  **kein Stroking**, `PreserveCurves` ist Default.
- **EPSG-Bindung**: `!!@ epsg=<code>`-Konvention (Koordinatendomäne/
  Klasse/Modell), `--default-crs EPSG:<code>` (CLI-Option), sonst fail
  closed.
- **Secondary Geometry Tables** für GeoPackage (eine Geometriespalte pro
  Feature-Tabelle, `T_Id` = PK+FK 1:1); PostgreSQL mit mehreren
  Geometriespalten pro Tabelle.
- **Lokale WKB-Codecs** (`ili2db::geometry`, kein GEOS, keine DB):
  `IomToWkbConverter` (verlustfrei curved: CircularString/CompoundCurve/
  CurvePolygon/MultiCurve/MultiSurface, ISO/SQL-MM-Z-Codes) und
  `WkbToIomDecoder` (linear+curved, 2D/3D, NDR/XDR, ISO/EWKB) —
  Kreisbogen-Roundtrip byte-identisch, Arc-Kontrollpunkt bleibt exakt
  erhalten; iox-gestrokte WKB wird interop-fähig dekodiert.
- **`ili2db::gpkg::GeoPackageGeometryCodec`**: reiner GeoPackageBinary-
  Bytecodec (Header, Flags, SRID, Envelope XY/XYZ/XYM/XYZM, strikte
  Validierung), ohne SQLite.
- Tests: WKB-Golden-Vektoren, verlustfreier Arc-Roundtrip (2D/3D,
  Polygon mit Loch), malformed Blobs, GPKG-Blob-Goldens,
  Mapping-Geometrie-Unit-Tests; Korpus 4xx (6 positive + 1 negativ);
  **Oracle-Differentialtest jetzt 30/30 grün** (Java läuft mit
  `--defaultSrsCode` aus der epsg-Konvention).

### Phase 3 – Vollständiger Mapping-Kern des smart2-v1-Profils

Umgesetzt (Profile-Entscheide: `docs/decisions/ADR-0001-smart2-v1-profile.md`):

- **Vererbung (3A)**: `InheritancePlanningPass` (in `ModelIndexPass`
  integriert) mit smart2-Klassifikation — konkrete Klassen
  `NewAndSubclass` (eigene Tabelle), abstrakte `Subclass` (Attribute in
  alle Nachfahren kopiert, alle Vorfahren, eigene zuerst), lightweight
  Assoziationen embedded; `InheritanceMapping`/Table-Chains/`T_Type`-
  Mechanik (im Standardprofil inaktiv) und polymorphe Klassenauflösung.
- **Structures (3B)**: eine Tabelle pro konkreter Structure-Klasse,
  Parent-Spalten pro (Owner-Tabelle, Attribut), `T_Seq`, verschachtelte
  Structures, Structure-Vererbung (abstrakte Basen kopiert); polymorphe
  und rekursive Structures fail closed.
- **Primitive Collections (3C)**: Secondary-Collection-Tabellen mit
  Parent-FK, Wert-Spalte und `T_Seq`; 2.4-Multi-Values.
- **Referenzen und Assoziationen (3D)**: `ReferenceMapping` (intern
  FK / extern varchar / polymorph pro Zielspalte), Assoziationstabellen
  (Rollen NOT NULL, eigene Attribute), lightweight embedded role
  (genau eine Rolle, Java-Regel), ordered roles (`<rolle>_T_Seq`),
  Strongness im IR, 2.4-Referenzen inkl. Collections.
- **Metadata-Plan (3E)**: Class-/Attr-Name-Records, Inheritance-Entries,
  Profile/Settings.
- **Java-Oracle**: `test/oracle/`-Harness (JDK-11-Build des gepinnten
  Java-ili2db, Docker-PostGIS, Normalisierung, Vergleich) — **24/24
  Differentialfälle grün**, eine dokumentierte Profil-Abweichung
  (externe Referenzen gemäss 03 §11.2). SQL-Reserved-Word-Naming
  (Java-Keyword-Union) übernommen.
- Testkorpus: 47 Mappingfälle (2xx + 3xx, ≥ 35 gefordert) mit reviewed
  Goldens je Backend; Validator-Negativtests für jede Invariante;
  `docker/compose.yml` (gepinnte PostGIS-Instanz, Healthcheck).

### Phase 2 – RelationalModel für einfache Klassen und primitive Attribute

Umgesetzt:

- `MappingOptions` (Profil `ili2db-smart2-v1`, Inheritance/ArcStorage,
  Naming-Optionen, Basket-/Dataset-/TID-Optionen, Default-CRS),
  `BackendCapabilities` mit Factories `postgresCapabilities()` und
  `geoPackageCapabilities()`.
- `NamingPolicy`/`NameRegistry`: Normalisierung, Topic-/FQN-Qualifikation,
  deterministische Kollisionsauflösung, Trunkierung auf das
  Backend-Identifier-Limit (63), reservierte Systemspaltennamen.
- `RelationalModel` (immutabel, nur über Builder/Planner konstruierbar),
  `TableMapping`/`ColumnMapping`/`ClassMapping` mit stabilen, von
  SQL-Namen getrennten IDs, Systemspalten `t_id`/`t_basket`/`t_ili_tid`,
  primitive `ScalarMapping`s, Enum als Text, `MetadataPlan`,
  `MappingValidator` (alle anwendbaren Invarianten aus 03 §19 inkl.
  vorwärtskompatibler Checks für Phase 3/4), kanonischer JSON-Serializer
  und `fingerprint()`.
- `MappingPlanner` mit deterministischen internen Passes
  (`ModelIndexPass`, `ClassTablePlanningPass`, `PropertyPlanningPass`,
  `MetadataPlanningPass`, `MappingValidationPass`); gleiche Eingabe ⇒
  byte-identisches canonical JSON (100×-Test).
- Fail-closed: Vererbung, Structures, Collections, Referenzen,
  Assoziationen, Views und Geometrien erzeugen `UnsupportedFeature` mit
  Modell-/Klassen-/Property-Kontext; unbekannte Profile erzeugen
  `UnsupportedMappingProfile`.
- `inspect-mapping --model A.ili [--backend postgres|gpkg] [--format
  canonical-json]` in allen drei Frontends (Vertrag:
  `docs/mapping-json.md`).
- Testkorpus 2xx (21 Fälle: 14 positive flache Modelle inkl.
  Namenskollisionen, Identifier-Limits, OID/UUIDOID, leere Klassen,
  transiente Properties; 7 negative Fail-closed-Fälle) mit reviewed
  Goldens je Backend.

### Phase 1 – `ModelView` und Modellinspektion

Umgesetzt:

- Stabile ID-Typen (`ModelId`, `TopicId`, `ClassId`, `PropertyId`,
  `DomainId`) auf FQN-Basis, hashbar und serialisierbar
  (`include/ili2db/model/Ids.h`).
- `ModelView` (`include/ili2db/model/ModelView.h`): Modelle, Topics
  (inkl. verschachtelter), Klassen, Transferklassen, `ClassInfo`/
  `PropertyInfo`/`OidInfo`, `Multiplicity`, `ResolvedType`
  (Scalar/Geometry/Reference/Structure/Collection), Typalias-Auflösung,
  Vererbungsketten, normative Transferreihenfolge (an `iox-cpp`
  ausgerichtet), Transient-Ausschluss, `concreteReferenceTargets()`
  (polymorphe Expansion), `crs()` (Koordinationsdomäne; EPSG-Bindung
  folgt in Phase 4).
- `inspect-model --model A.ili [--format json]` in allen drei Frontends
  (`ili2pg`/`ili2gpkg`/`ili2db`) mit kanonischem, deterministischem JSON
  (Vertrag: `docs/model-inspection-json.md`).
- Testkorpus `test/cases/` (12 Modelle): scalar basics, inheritance,
  structure, primitive list/bag (2.4), reference (2.4), association/
  lightweight association, aggregation/composition, enum, OID/UUIDOID,
  Coord/Polyline/Surface/Area/Multi-Geometrien, transient property,
  2.4-Multi-Values/References — je mit reviewed Golden
  `expected-model.json`.
- Unit-Tests für IDs und ModelView-Semantik; Korpus-Test prüft zusätzlich,
  dass keine Property einen unbekannten ResolvedType hat; CLI-Golden-Test
  vergleicht die Binärausgabe byte-identisch.
- `ili2db-model` ist jetzt eine statische Bibliothek; die konkreten
  Metamodell-Header bleiben privat (kein Metamodell-Pointer in der
  Public API).

Beobachtungen der gepinnten ilic-Baseline (dokumentiert, nicht geändert):
die aktive Parser-Grammatik weicht von den im Repo abgelegten `.g4`-Dateien
ab (Properties in Klammern nach dem Namen, `OID AS` auf Topic-Ebene,
Pfeil-Rollensyntax `--`/`-<>`/`-<#>`, `REFERENCE TO` in Klassen erst ab
2.4, TRANSIENT-Attribute verlangen einen Faktor).

### Phase 0 – Repository, Build und Dependency-Canary

Umgesetzt:

- C++17-Build mit `CMakeLists.txt` und Modulen `cmake/`.
- CMake-Targets: `ili2db-core` (Version + typisierte Fehler), `ili2db-model`
  und `ili2db-mapping` (Modulgrenzen; Fachlogik folgt in Phase 1/2),
  `ili2db-cli-common`, native Executables `ili2pg`, `ili2gpkg` sowie das
  optionale Entwicklerfrontend `ili2db`.
- Dependencies `ilic-fork` und `iox-cpp` auf gepinnten Baseline-Commits
  (`docs/reference-baseline.md`), mit `find_package`-Pfad und kontrolliertem
  FetchContent-/Source-Dir-Fallback; Link gegen `ilic::core` und `iox::ilic`.
- Build-Optionen: `ILI2DB_BUILD_TESTS`, `ILI2DB_BUILD_CLI`,
  `ILI2DB_ENABLE_POSTGRES` (Auto-Detection über libpq; Hints:
  `ILI2DB_POSTGRESQL_ROOT`), `ILI2DB_ENABLE_GPKG` (OFF),
  `ILI2DB_BUILD_EXAMPLES`, `ILI2DB_ENABLE_INSTALL`, `ILI2DB_WARNINGS_AS_ERRORS`.
- CLI-Zwischenstand: `ili2pg version`, `ili2pg doctor` (meldet den noch nicht
  einkompilierten DB-Support), `ili2pg --help`; analog `ili2gpkg` und `ili2db`.
- Tests über `ctest`: Core-Unit-Tests, ilic-Compiler-Canary
  (`ModelCompilation`), iox-Canary (`IlicModelIndex`), CLI-Smoke-Test,
  Modulabhängigkeits-Guard, Installiertes-Package-Consumer-Test.
- CI: Linux x64, macOS arm64, Windows x64 (`.github/workflows/ci.yml`).
- Installierbares CMake-Package `ili2db`, von einem separaten Consumer-Projekt
  findbar (`test/consumer/`).

Noch nicht umgesetzt (bewusst, folgt in späteren Phasen):
GeoPackage-Export/Cross-Compatibility (Phase 9).

## Entwicklung: lokale CLI und Docker-PostGIS (ab Phase 5)

Der Happy Path ist `12-local-cli-and-docker-development.md` §4:

```bash
# 1. libpq auf dem Host bereitstellen (Build-Hinweis für z.B. conda/brew):
#    cmake -B build -DILI2DB_POSTGRESQL_ROOT=/pfad/zu/libpq
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release

# 2. gepinnte PostGIS-Instanz starten (nur die DB läuft im Container)
docker compose -f docker/compose.yml up -d postgis
docker compose -f docker/compose.yml exec -T postgis \
    pg_isready -U ili2db -d ili2db_test

# 3. lokal bauen und Schema erzeugen
cmake --build build --target ili2pg
./build/ili2pg create-schema \
    --model test/cases/300_inheritance_abstract_base/model.ili \
    --dbhost localhost --dbport 55432 --dbdatabase ili2db_test \
    --dbusr ili2db --dbpwd ili2db --dbschema meine_testdaten

# 4. Tests
ctest --test-dir build --output-on-failure
```

Der PostgreSQL-Integrationstest `ili2db_pg_integration` überspringt sich
selbst (Exit 77), wenn Docker-PostGIS nicht erreichbar ist; Unit-Tests des
Mapping-/Codec-Kerns benötigen kein Docker.
