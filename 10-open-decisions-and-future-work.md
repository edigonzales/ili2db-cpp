# 10 – Offene Entscheide und spätere Ausbaupfade

## 1. Zweck

Diese Punkte sind bewusst **nicht** vor Beginn der Kernimplementierung zu entscheiden. Der Code soll Erweiterung erlauben, aber keine hypothetische Komplexität vorwegnehmen.

## 2. Exakte Java-smart2-Detailkompatibilität

Die Grundstrategie ist festgelegt; einzelne Naming-/Trafo-Details müssen mit dem Oracle-Korpus bestimmt werden.

Vorgehen:

1. Minimalmodell schreiben.
2. Java ili2pg/ili2gpkg mit explizitem smart2 ausführen.
3. Schema + `T_ILI2DB_*` normalisieren.
4. C++-Plan vergleichen.
5. Entscheidung als Test fixieren.

Keine Interpretation allein anhand des Java-Quellcodes, wenn Verhalten ausführbar messbar ist.

## 3. Sequence-Basis 0 oder 1

`T_Seq`-Konvention für LIST/Structures wird in Phase 3 anhand Java-Oracle eindeutig fixiert.

Das IR behandelt Sequenz zunächst als Integer ohne Annahme über Startwert.

**Entschieden in Phase 6** (ADR-0004): LIST-Positionen sind 0-basiert
(`T_Seq` = 0..n-1), im Integrationstest fixiert.

## 4. Structure Parent-Storage

Java ili2db hat historisch mehrere Parent-/Attribute-Muster. Der C++-IR modelliert abstrakt `ParentLinkMapping`.

In Phase 3 wird für den smart2-v1-Profile anhand der Java-Metadaten exakt festgelegt:

- per-Property Parent-FK-Spalten vs. generische `T_Parent*`-Spalten,
- Verhalten bei derselben Structure-Klasse in mehreren Owner-Properties,
- Verhalten bei polymorphem Parent.

Die Runtime darf davon erst implementiert werden, wenn diese Tests grün sind.

## 5. Referenzstorage bei polymorphen Targets

Mögliche Varianten:

- gemeinsamer `T_Id`-Raum und ein FK-artiges Feld,
- mehrere Zielspalten,
- Text-OID bei nicht eindeutigem Ziel.

Für smart2-v1 wird das Java-Verhalten pro Fall empirisch fixiert. `ReferenceMapping` ist absichtlich flexibel genug, mehrere Targets zu kennen.

## 6. Modellpersistierung

Zu klären in Phase 5:

- welche MODEL-Spalten Java 5.5.3 zwingend erwartet,
- ob komplettes Modellfile, Name/Version oder beides geschrieben wird,
- Verhalten bei importierten Basismodellen.

Ziel: Export ohne externe Modeldir, wenn Java-kompatible Metadaten dies zulassen.

## 7. iox-cpp WKB→IOM

Initial lokale Implementierung in `ili2db-cpp`.

Nach Phase 7 prüfen:

- ist Decoder allgemein genug?
- verwendet `duckdb-interlis` ihn ebenfalls sinnvoll?
- kann eine neue additive `iox::geometry::WkbGeometryConverter`-API entstehen?

Nur dann upstreamen. Bestehende `IomGeometryConverter`-API unverändert lassen.

## 8. Multi-SRS / deferred generics

Nicht im MVP, aber `ModelView::crs(..., GenericBindingSet)` und `CrsBinding` sind vorbereitet.

Später braucht es:

- Context-/Generic-Binding-Auflösung aus ilic.
- möglicherweise mehrere physische Tabellen/Geometry-Spalten pro EPSG-Variante oder andere Strategie.
- Java `useEpsgInNames`/SRS assignment Oracle-Analyse.

Das ist ein eigener Feature-Track, nicht Teil der ersten Implementierung.

## 9. Arc-Stroking als Kompatibilitätsprofil

Native Curves sind **kein offener Zukunftsentscheid mehr**: Das MVP erhält INTERLIS-Kreisbögen verlustfrei. PostgreSQL verwendet SQL/MM-/PostGIS-Curves; GeoPackage verwendet die standardisierte Non-Linear Geometry Types Extension.

Offen für später bleibt nur ein explizites verlustbehaftetes Profil, z.B.:

- `portable-stroked-v1`

Dieses Profil dient ausschliesslich der Interoperabilität mit Clients, die nicht-lineare Geometrien nicht lesen können. Es benötigt eine dokumentierte Toleranz und eigene Roundtrip-/Approximationstests. Es darf die verlustfreie Default-Semantik nicht verändern.

## 10. Views

Transferable Views können später wie read/write Transferobjekte behandelt werden, benötigen aber zusätzliche Analyse von:

- View Topics,
- transient/derived Views,
- OID-Semantik,
- Java ili2db Mapping.

Bis dahin fail closed.

## 11. DB Constraints

Nach 1.0 können optionale DB-Constraints ergänzt werden:

- Unique,
- numeric range,
- text length/regex soweit sinnvoll,
- date/time ranges,
- type discriminator constraints.

Wichtig: Diese sind Datenbankhilfen, **kein Ersatz für INTERLIS-Validierung**.

## 12. Update / Replace / Delete

Java `TransferFromXtf` zeigt erhebliche zusätzliche Komplexität:

- bestehende Dataset/Basket-Ermittlung,
- Objektvergleich,
- referenzielle Reihenfolge,
- Delete across inheritance/secondary tables,
- import-operation metadata.

Deshalb eigener späterer Track:

1. Dataset delete.
2. Replace als delete+import in Transaction.
3. Update mit TID-basiertem Identity lookup.
4. inkrementelle XTF operations.

Nicht vorher in ImportSession hineinmischen.

## 13. Spatial Index GeoPackage

Nach funktionalem Roundtrip:

- RTree Extension.
- Trigger.
- SQLite custom functions für Envelope/Empty, falls nötig.
- Test mit GDAL/QGIS.

## 14. Naming Profiles

MVP: ein kompatibles Naming.

Später:

- fully qualified.
- topic-qualified.
- no optimization.

Jeder neue Naming Profile braucht eigene Metadata-/Cross-Tests.

## 14a. Constraint-/Index-Namenlängen (Phase-6-Befund)

FK-/Index-`stableName`s werden aus stabilen IDs (FQN + Spaltenname)
gebildet und können das PostgreSQL-Identifier-Limit (63 Byte)
überschreiten — beobachtet bei Referenz-Collections. PostgreSQL kürzt
dann still (NOTICE); kollidierende Kürzungen wären ein
Korrektheitsrisiko. Fix gehört in die Naming-Schicht (deterministische
Kürzung in `NameRegistry`/`MappingValidationPass`, Phase 10
Hardening); bis dahin gilt: kein fachlicher Datenverlust, nur
Server-seitige Namenskürzung.

## 14b. Eingebettete Assoziationen: Java-Reader-Formen (Phase-7-Befund)

Die gepinnte Java-Version akzeptiert für 2.3-XTF eingebettete
Assoziationen mit Attributen nur in Formen, die weder der iox-Writer
noch die naheliegenden Shapes exakt erzeugen (getestet: FQN/Kurzname ×
direkte/gewrappte Attribute — alle abgelehnt). Die C++-eigenen Formen
roundtrippen korrekt; die Java-Interoperabilität für embedded
Assoziationen mit Attributen ist deshalb als nicht unterstützt
deklariert (ADR-0005). Zusätzlich verlangt der gepinnte iox-2.3-Writer
TIDs für alle Top-Level-Objekte, während Javas Validator sie bei
Assoziationen verbietet — standalone Assoziationen sind daher ebenfalls
aus der Java-Cross-Matrix ausgenommen. Ein Upstream-Erweiterungsvorschlag
für iox (optionale TID-Unterdrückung) ist der Weg für eine spätere
Harmonisierung.

## 15. Weitere DB-Backends

Der Architekturtest für eine neue DB lautet:

> Kann sie durch `BackendCapabilities`, `SqlDialect`, `Connection`, GeometryBinder und MetadataDialect ergänzt werden, ohne `MappingPlanner` fachlich zu ändern?

Wenn nein, ist zuerst zu prüfen, ob das Problem wirklich fachlich oder nur Backend-Implementation ist.

## 16. DuckDB-Integration

`duckdb-interlis` bleibt unverändert. Später kann es freiwillig Teile von `ili2db::model`/`mapping` verwenden.

Das ist **kein** Ziel des ili2db-cpp MVP und darf nicht als Grund dienen, die neue API auf DuckDB-Bedürfnisse zuzuschneiden.

## 17. C API / Bindings

Erst bei realem Consumer-Bedarf. Eine C API sollte auf `Engine`/Request-Level liegen, nicht den ganzen Mapping-IR ABI-stabil machen.

## 18. Licensing / Clean-room

Das neue Repository sollte die gewünschte eigene Lizenz verwenden können, sofern Dependencies dies erlauben.

Entwicklungsregel:

- Verhalten analysieren.
- kleine Testfälle gegen Java-Oracle schreiben.
- C++-Design selbständig implementieren.
- keine mechanische Zeile-für-Zeile-Übersetzung von LGPL-Java-Klassen.

Die vorliegende Spezifikation beschreibt Verhalten und Architektur, nicht kopierten Quellcode.

## 19. WASM-Browser-Builds (gpkg / duckdb)

Nach 1.0 ist ein WASM-Track für die dateibasierten Backends realistisch:

- GeoPackage: sqlite3-Amalgam mit Emscripten bzw. offizielles `sqlite3.wasm` (OPFS), unter derselben sqlite3-C-API.
- DuckDB: offizielles `@duckdb/duckdb-wasm` (OPFS/FileSystem).
- ilic-fork läuft bereits als WASM (`@ilic/compiler-wasm`); das WASM-ABI wird durch ili2db-cpp nicht angefasst (00 §5.1).
- Die WASM-API liegt auf Engine-Level (analog §17): XTF-Content rein, Datei-Blob raus. Ein Browser-Roundtrip-Test prüft die erzeugte Datei zusätzlich mit GDAL/ogrinfo oder Java-Oracle.

Der Track braucht keinen Umbau des Mapping-Kerns: nur WASM-Varianten der `Connection`-Implementierungen hinter der db-Naht (02 §8) und eine dünne Engine-Fassade. iox-cpp-WASM-Portierbarkeit ist erwartbar, aber unverifiziert; falls nötig, eigener additiver Upstream-Track (AGENTS.md §9).

Tür-offen-Halter, im MVP ohne Zusatzaufwand erfüllbar:

- MUST ab Phase 8: `SqliteConnection` öffnet die DB ausschliesslich über die sqlite3-C-API (VFS-Name), nicht über `std::filesystem`-Pfade. OPFS-/In-Memory-VFS ist dann später ein Konfigurationswechsel, kein Codeumbau.
- bereits MUST: keine globalen Statics/Caches (00 §7), XTF-Streaming über `std::istream`/`std::ostream` (02 §9).

Nicht Teil dieses Tracks: PostgreSQL im Browser (libpq bräuchte einen WebSocket-Tunnel).
