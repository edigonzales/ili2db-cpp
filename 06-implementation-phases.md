# 06 – Verbindliche Implementierungsphasen

## 1. Grundregel

Die Phasen werden **in dieser Reihenfolge** umgesetzt. Eine folgende Phase darf erst begonnen werden, wenn alle Exit-Kriterien der aktuellen Phase erfüllt sind.

Ein Coding-Agent darf innerhalb einer Phase in kleine PRs unterteilen. Er darf aber keine spätere Funktion „schon schnell mitbauen“, wenn dadurch die Schichtgrenzen verschwimmen.

## Phase 0 – Repository, Build und Dependency-Canary

### Ziel

Ein sauberes neues Repository, das `ilic-fork` und `iox-cpp` als externe SDKs konsumiert und auf allen Zielplattformen baut.

### Deliverables

```text
CMakeLists.txt
cmake/
include/ili2db/
src/
test/
examples/
docs/
AGENTS.md
```

Targets zunächst:

```text
ili2db-core
ili2db-model
ili2db-mapping
ili2db-cli-common
ili2pg          # lokales natives User-Executable, Backend ab Phase 5 aktiv
ili2gpkg        # lokales natives User-Executable, Backend ab Phase 8 aktiv
```

Ein optionales `ili2db` Unified-Executable MAY zusätzlich gebaut werden.

### Implementieren

- C++17.
- `find_package(ilic CONFIG REQUIRED)` bzw. kontrollierter FetchContent-Fallback.
- `find_package(iox CONFIG REQUIRED)` bzw. kontrollierter Fallback.
- Link gegen `ilic::core` und `iox::ilic`.
- Build-Optionen:
  - `ILI2DB_BUILD_TESTS`
  - `ILI2DB_BUILD_CLI`
  - `ILI2DB_ENABLE_POSTGRES` zunächst OFF/optional
  - `ILI2DB_ENABLE_GPKG` zunächst OFF/optional
- gemeinsamer CLI-Controller und native Frontends.
- `ili2pg version` / `ili2pg doctor` (vor Phase 5 darf `doctor` den noch nicht einkompilierten DB-Support entsprechend melden).
- optional `ili2db version` als Entwicklerfrontend.

### Tests

- minimaler Compiler-Canary: ein winziges ILI-Modell via `ModelCompilation` kompilieren.
- minimaler iox-Canary: `IlicModelIndex` konstruieren.
- Include-/CMake-Consumer-Test aus einem separaten Testprojekt.
- CI Linux x64, macOS arm64, Windows x64.

### Exit-Kriterien

MUST:

- alle drei Plattformen grün.
- keine Änderung an `ilic-fork`, `iox-cpp`, `duckdb-interlis`, `interlis-language-tools`.
- installierbares CMake-Package für `ili2db` kann von einem leeren Consumer gefunden werden.
- kein PostgreSQL-/SQLite-Code im Mapping-Modul.

### Funktionierender Zwischenstand

`ili2db version`, `ili2db doctor` und ein externer Consumer funktionieren.

---

## Phase 1 – `ModelView` und Modellinspektion

### Ziel

Das ilic-Metamodell wird über eine kleine stabile C++-Query-Schicht vollständig genug für das spätere Mapping erschlossen.

### Implementieren

- ID-Typen: `ModelId`, `TopicId`, `ClassId`, `PropertyId`, `DomainId`.
- `ModelView`.
- `ClassInfo`, `PropertyInfo`, `ResolvedType`, `Multiplicity`, `ReferenceInfo`, `GeometryInfo`, `OidInfo`.
- Typalias-Auflösung.
- Vererbungsketten.
- Transferproperty-Reihenfolge; wenn `iox::ilic::IlicModelIndex` passende stabile Informationen liefert, darf `ModelView` diese intern nutzen.
- `inspect-model` mit kanonischem JSON.

### Noch nicht implementieren

- SQL-Namen.
- Tabellen.
- Mappingstrategie.
- DB.
- XTF-Import.

### Testmodelle

Mindestens:

- scalar basics,
- inheritance,
- structure,
- primitive list/bag,
- reference,
- association/lightweight association,
- aggregation/composition,
- enum,
- OID/UUIDOID,
- Coord/Polyline/Surface/Area,
- Multi-Geometrien,
- transient property,
- 2.4 multi-value/reference cases.

### Golden Output

Für jedes Modell wird `inspect-model --format json` kanonisch gespeichert.

### Exit-Kriterien

- ModelView benutzt ausser intern keine langlebigen Metamodell-Pointer in Public API.
- alle IDs/FQNs stabil.
- jede Property aus dem Testkorpus hat korrekten ResolvedType und Cardinality.
- kein DB-/iox-Event-I/O in `model`.

### Funktionierender Zwischenstand

Das Tool ist ein brauchbarer INTERLIS-Model-Inspector.

---

## Phase 2 – RelationalModel für einfache Klassen und primitive Attribute

### Ziel

Der Mapping-Core funktioniert für flache Klassen ohne Vererbung, Structures, Referenzen und Geometrien.

### Implementieren

- `MappingOptions`.
- `BackendCapabilities`.
- `NamingPolicy`, `NameRegistry`.
- `RelationalModel`, `TableMapping`, `ColumnMapping`, `ClassMapping`.
- Systemspalten `T_Id`, Basket-Basis und optional `T_Ili_Tid`.
- primitive ScalarMappings.
- Enum als Text.
- `MappingValidator`.
- kanonischer JSON-Serializer nur für Debug/Tests.
- `inspect-mapping`.

### Tests

- 15+ kleine Modelle.
- gleiche Modell-/Options-Kombination 100-mal planen → byte-identisches canonical JSON.
- Namenskollisionen.
- Identifier-Limits PostgreSQL/GPKG.

### Exit-Kriterien

- keine DB.
- keine XTF-Datei notwendig.
- kein Mappingwissen ausserhalb `RelationalModel`.
- Unsupported Feature gibt expliziten Fehler, nicht halbes Mapping.

### Funktionierender Zwischenstand

Ein Modell kann als nachvollziehbares relationales Mapping inspiziert werden.

---

## Phase 3 – Vollständiger Mapping-Kern des smart2-v1-Profils

### Ziel

Das grösste Projektrisiko wird abgeschlossen, bevor echte DB-Implementierung beginnt.

### 3A – Vererbung

Implementieren:

- `InheritancePlanningPass`.
- `InheritanceMapping`.
- Table Chains.
- `T_Type`.
- PK/FK-Shared-ID-Modell.
- polymorphe Klassenauflösung.

Tests:

- abstract base + two subclasses,
- concrete base + subclass,
- drei Ebenen,
- Branching tree,
- OID nur in Subclass bzw. gemischte OID-Situation soweit erlaubt.

### 3B – Structures

Implementieren:

- `PropertyPath`.
- Structure Tables.
- ParentLinkMapping.
- 0..1.
- BAG/LIST.
- verschachtelte Structures.
- Structure-Vererbung.

### 3C – Primitive Collections

Implementieren:

- Secondary Collection Table.
- parent FK.
- value column.
- sequence.

### 3D – References und Associations

Implementieren:

- `ReferenceMapping`.
- interne/externe Referenzen.
- polymorphe Referenzziele.
- normale Association-Tabelle.
- lightweight embedded role.
- Association mit Attributen.
- ordered role.
- Strongness im IR.

### 3E – Mapping-Metadatenplan

Implementieren:

- Class-/Attr-name mappings.
- inheritance entries.
- table/column properties.
- profile/trafo settings.

### Tests

Mindestens 35 Mappingfälle insgesamt; siehe Dokument 07.

Differentialtests gegen Java ili2db beginnen hier bereits **ohne DB-I/O im C++-Produktcode**: Java erzeugt Testschemas in temporärer DB/GPKG; Test-Harness normalisiert diese in eine Schema-/Metadata-Beschreibung, die mit dem C++-Plan verglichen wird.

### Exit-Kriterien

- alle Nicht-Geometrie-Mappingfälle des MVP grün.
- Java-Oracle-Abweichungen sind entweder behoben oder als bewusste Profile-Differenz dokumentiert.
- MappingValidator vollständig grün.
- kein DB-Treiber in `mapping`.

### Funktionierender Zwischenstand

`inspect-mapping` beschreibt bereits komplexe INTERLIS-Modelle mit Vererbung, Structures, Collections und Associations vollständig.

---

## Phase 4 – Geometrie und CRS im Mapping-Core

### Ziel

Alle Geometry-Mappingentscheidungen werden abgeschlossen, weiterhin ohne DB-Zugriff.

### Implementieren

- `GeometryMapping`.
- Coord/MultiCoord.
- Polyline/MultiPolyline.
- Surface/Area/MultiSurface/MultiArea.
- 2D/3D.
- EPSG binding.
- Default-CRS-Option.
- verlustfreier Curve-Storage als Profilebestandteil (`PreserveCurves` = Default).
- SQL/MM-/GeoPackage-Curve-Codes für CircularString/CompoundCurve/CurvePolygon/MultiCurve/MultiSurface.
- `Stroke` nur als später erweiterbarer expliziter Kompatibilitätsmodus im Typmodell vorsehen; der Stroking-Algorithmus selbst ist **nicht** Voraussetzung dieser Phase.
- Secondary Geometry Tables für BackendCapabilities mit einem Geometry-Attribut pro Feature Table.
- lokaler `WkbReader`/`WkbToIomDecoder` für lineare und nicht-lineare unterstützte WKB-Typen.
- `GeoPackageGeometryCodec` darf als reine Bytecodec-Komponente bereits implementiert und unit-getestet werden, aber noch keine DB öffnen.

### Tests

- WKB Golden Vectors.
- IOM→WKB via iox und WKB→IOM lokal → semantische Geometry-Gleichheit.
- Polygon mit Loch.
- 3D.
- leere/ungültige BLOBs.
- Kreisbogen-Roundtrip deterministisch und verlustfrei (Arc-Mittelpunkt/Control-Point bleibt erhalten).

### Exit-Kriterien

- keine GEOS-Pflicht.
- keine PostGIS-Connection.
- Geometry IR auf beiden BackendCapabilities stabil.

### Funktionierender Zwischenstand

`inspect-mapping` liefert das komplette MVP-Mapping inklusive Geometry/CRS; Geometry-Codecs sind isoliert nutzbar.

---

## Phase 5 – Schema-IR, Metadata-IR und PostgreSQL-Schemaerzeugung

### Ziel

Erstmals eine echte Datenbank erzeugen, aber noch keine Nutzdaten importieren.

### Implementieren

- vollständiges `schema::Schema` IR.
- `SchemaLowerer`.
- `PostgresDialect`.
- `PgConnection`/RAII.
- Transaction/PreparedStatement-Grundlagen.
- PostGIS availability check.
- `MetadataRepository` Writer für initiales Compatibility-Set.
- `ili2pg create-schema` gegen eine lokal erreichbare DB.
- `PgSchemaInspector`.
- verbindliche Docker-Compose-PostGIS-Entwicklungsumgebung gemäss `12-local-cli-and-docker-development.md`; **nur die DB läuft im Container**.

### Tests

- DDL Golden.
- PostgreSQL/PostGIS aus dem gepinnten Docker-Compose-Setup; lokale `ili2pg`-Binary verbindet sich über TCP.
- tatsächliches Schema introspektieren.
- Metadaten lesen und mit geplantem `MappingCatalog` vergleichen.
- Java ili2pg erzeugt Schema für gleichen Mini-Testfall; normalisierte Struktur vergleichen.

### Exit-Kriterien

- DB wird vollständig in einer Transaction bzw. sicherem Create-Ablauf erzeugt.
- keine Nutzdaten nötig.
- alle bisherigen pure-mapping Tests bleiben grün.
- unterstützte Metadaten können direkt nach Create wieder gelesen werden.

### Funktionierender Zwischenstand

Ein Benutzer kann aus einem komplexeren `.ili` ein PostgreSQL/PostGIS-Schema inklusive ili2db-Metadaten erzeugen.

---

## Phase 6 – PostgreSQL Import

### Ziel

XTF 2.3/2.4 vollständig in ein neu erstelltes PostgreSQL-Schema importieren.

### Implementieren

- `ImportSession`.
- `EventImporter`.
- `ObjectRowEncoder`.
- `StructureRowEncoder`.
- `CollectionRowEncoder`.
- `AssociationRowEncoder`.
- `IdentityMap`.
- `DeferredReferenceQueue`.
- `StatementCache`.
- `ValueCodec`.
- Geometry binding.
- Dataset/Basket Writer.
- `ili2pg import`.

### Umsetzung in Subschritten

1. flache primitive Klassen.
2. OID/Basket.
3. Vererbung.
4. Structures/Collections.
5. References.
6. Associations.
7. Geometrien.

Jeder Subschritt erhält Integrations-Tests, bevor der nächste beginnt.

### Exit-Kriterien

- kompletter PostgreSQL-MVP-Korpus importiert.
- FK/Referenzen korrekt.
- Forward refs im Test.
- Fehler → Rollback.
- keine Validierungsabhängigkeit.
- grosse Streaming-Testdatei mit konstantem bzw. kontrolliertem Speicherverbrauch.

### Funktionierender Zwischenstand

`ili2pg create-schema` + `ili2pg import` ist als **lokal gestartetes natives Programm** gegen die Docker-PostGIS-DB praktisch nutzbar.

---

## Phase 7 – PostgreSQL Export und erster vollständiger Roundtrip

### Ziel

PostgreSQL ist bidirektional fertig.

### Implementieren

- `MetadataRepository` Reader.
- Modellquellen aus `T_ILI2DB_MODEL`.
- `ExportSession`.
- `ClassReadPlanBuilder`.
- `ObjectAssembler`.
- `ExportLookup`.
- Structure/Collection query plans.
- Reference SQL-ID→TID.
- Geometry DB→WKB→IOM.
- `ili2pg export`.

### Cross-Implementation-Tests

Für jeden unterstützten Kernfall:

A. C++ create + C++ import + C++ export.

B. Java ili2pg create/import → C++ export.

C. C++ create/import → Java ili2pg export.

D. optional: Java create → C++ import in Java-Schema → C++ export.

### Exit-Kriterien

- semantischer XTF-Roundtrip für kompletten Postgres-MVP-Korpus.
- Java↔C++-Matrix grün für deklarierte kompatible Fälle.
- Export funktioniert ohne erneute Angabe aller Mappingflags; DB-Metadaten genügen.

### Funktionierender Zwischenstand

PostgreSQL/PostGIS ist ein vollständiges End-to-End-Produkt.

**Erst jetzt darf GeoPackage-Runtime begonnen werden.**

---

## Phase 8 – GeoPackage Schema und Import

### Ziel

Dasselbe Mapping und dieselbe Importlogik auf GeoPackage bringen.

### Implementieren

- `SqliteConnection` (öffnet die DB ausschliesslich über die sqlite3-C-API/VFS, keine `std::filesystem`-Pfade; WASM-Tür-offen-Halter, 10-open-decisions §19).
- `GeoPackageInitializer`.
- `GeoPackageDialect`.
- `GeoPackageCatalogWriter`.
- GeoPackage Geometry binding über bereits getesteten Codec.
- MetadataRepository für SQLite.
- `create-schema --backend gpkg`.
- `import --backend gpkg`.
- `GeoPackageSchemaInspector`.

### Exit-Kriterien

- erzeugte Datei wird von mindestens einem unabhängigen GeoPackage-Reader als gültig erkannt, z.B. GDAL/ogrinfo in CI sofern verfügbar.
- gpkg-Systemtabellen korrekt.
- Geometry metadata korrekt.
- kompletter MVP-Korpus importiert.
- keine Mapping-Sonderlogik im Backend.

### Funktionierender Zwischenstand

GeoPackage kann erzeugt und mit XTF befüllt werden.

---

## Phase 9 – GeoPackage Export und Cross-Compatibility

### Ziel

GeoPackage bidirektional abschliessen.

### Implementieren

- Geometry blob decode.
- GeoPackage Export queries.
- Metadata Reader.
- `export --backend gpkg`.

### Tests

A. C++ create/import/export.

B. Java ili2gpkg create/import → C++ export für unterstütztes Profile.

C. C++ create/import → Java ili2gpkg export.

D. GDAL/QGIS-lesbare Geometry-Metadaten als Smoke-Test.

### Exit-Kriterien

- kompletter GeoPackage-MVP-Korpus semantisch roundtrip-fähig.
- Java-Cross-Matrix für deklarierte Fälle grün.

### Funktionierender Zwischenstand

Beide initialen Backends sind End-to-End nutzbar.

---

## Phase 10 – Hardening und Release 1.0 Candidate

### Ziel

Nicht neue Breite, sondern Zuverlässigkeit.

### Implementieren

- Performanceprofiling.
- Prepared-statement batching, wenn messbar nötig.
- Memory limits.
- verbesserte Diagnostics.
- corrupted metadata handling.
- Schema mismatch detection.
- Packaging/vcpkg falls gewünscht.
- API docs.
- CLI docs.
- Upgrade-/Compatibility policy.

### Testausbau

- grössere reale Modelle.
- mindestens ein DMAV-/MGDM-artiger Realmodell-Smoke-Test, ohne daraus den ganzen Produkt-Scope abzuleiten.
- Sanitizer CI auf Linux/macOS.
- Fuzztests für lokale WKB/GPKG-Decoder.
- reproducible mapping snapshots.

### Exit-Kriterien

- keine bekannten P0/P1-Datenverlustbugs.
- Performance für praxisnahe Transfers akzeptabel.
- vollständige Feature-Matrix dokumentiert.
- Release Notes nennen bewusst nicht unterstützte Java-Funktionen.

---

## Phase 11+ – optionale Erweiterungen

Nur nach stabilem Kern:

- smart1 lesen/erzeugen.
- weitere Java-Transformationsprofile.
- Multi-SRS/deferred generics.
- transferable Views.
- Update/Replace/Delete.
- GeoPackage RTree.
- Unique/Numeric/Text/DateTime DB checks.
- enum lookup tables/text columns.
- Catalogue-/Multilingual-Spezialtransformationen.
- WKB→IOM-Code nach `iox-cpp` upstreamen.
- weitere DB-Backends.

## 2. Verbotene Abkürzungen

Ein Agent darf nicht:

- PostgreSQL-Code bereits in Phase 2 hinzufügen.
- Structures als JSON speichern, nur weil relationales Mapping noch fehlt.
- GeoPackage vor dem vollständigen PostgreSQL-Roundtrip implementieren.
- fehlende Referenzauflösung durch Speichern des TID-Strings in jedem Fall umgehen.
- Mapping-Abweichungen als „später testen“ markieren und trotzdem Phase abschliessen.
