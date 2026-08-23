# 01 – Analyse der Referenzimplementierung und Ableitungen

## 1. Analysierter Java-Stack

Die Spezifikation basiert auf einer Quellcodeanalyse von `claeis/ili2db` 5.5.x und seiner relevanten Architektur. Besonders wichtig waren:

- `mapping/Viewable2TableMapper.java`
- `mapping/ViewableWrapper.java`
- `mapping/StructAttrPath.java`
- `mapping/NameMapping.java`
- `fromili/TransferFromIli.java`
- `fromili/FromIliRecordConverter.java`
- `converter/AbstractRecordConverter.java`
- `fromxtf/TransferFromXtf.java`
- `fromxtf/FromXtfRecordConverter.java`
- `toxtf/TransferToXtf.java`
- `toxtf/ToXtfRecordConverter.java`
- `base/DbNames.java`
- PostgreSQL- und GeoPackage-spezifische Module
- `claeis/ehisqlgen` für das relationale Schema-/DDL-Modell

## 1.1 Abhängigkeitsbild des Java-Stacks

Das relevante Java-System lässt sich für dieses Projekt grob so zerlegen:

```text
ili2db
 ├─ ili2c-core / ili2c-tool    Modellcompiler und reiches Metamodell
 ├─ iox-ili                    model-aware Transfer, IOM/IOX Hilfen
 ├─ ehisqlgen                  DB-neutrales relationales Schema + DDL
 ├─ ehibasics                  Hilfstypen/Logging/Settings
 └─ JDBC-Treiber               PostgreSQL, SQLite usw.
```

Für `ili2db-cpp` wird davon **nicht** jede Bibliothek nachgebaut:

| Java-Baustein | C++-Entsprechung | Entscheid |
|---|---|---|
| ili2c | `ilic-fork` | vorhanden, wiederverwenden |
| iox-ili / iom_j | `iox-cpp` | vorhanden, wiederverwenden |
| ehisqlgen | `ili2db::schema` | klein neu implementieren |
| ehibasics Settings/Logging | Core/CLI | nicht portieren |
| validator | keine | explizit out of scope |
| JDBC | `db` + libpq/sqlite3 | dünn neu implementieren |

`iox-ili` enthält in Java weit mehr als reines XTF-Parsen, u.a. Modell-/Transferhilfen und verschiedene Filter. Für den C++-Scope sind die bereits in `iox-cpp` vorhandenen Event-/IOM-/ModelIndex-Schnittstellen ausreichend; Rounder-, Translate- und Validator-Pipelines werden nicht als versteckte transitive Pflicht übernommen.

## 1.2 Java-Klassen → vorgeschlagene C++-Verantwortung

| Java | Hauptverantwortung | C++-Ersatz |
|---|---|---|
| `Viewable2TableMapper` | Strategiewahl + Objekt/SQL-Abbildung | `MappingPlanner` + interne Planning Passes |
| `ViewableWrapper` | implizite Table/Class Mapping State | `ClassMapping`, `TableMapping`, `InheritanceMapping` |
| `ColumnWrapper` | Property/Column-Zuordnung | `ColumnMapping` + `PropertyMapping` |
| `StructAttrPath` | Pfad in Structures/Expansion | `PropertyPath` |
| `NameMapping` | Ili↔SQL Naming/Kollisionen | `NamingPolicy` + `NameRegistry` |
| `TrafoConfig` | Mappingentscheidungen | versioniertes `MappingOptions`/Profile + persistierter MetadataPlan |
| `TransferFromIli` | Schema-Orchestrierung | `MappingPlanner` → `SchemaLowerer` |
| `FromIliRecordConverter` | Tabellen-/Spaltenerzeugung | `SchemaLowerer` |
| `AbstractRecordConverter` | gemeinsame Typ-/Geometry-/ID-Hilfen | `ValueCodec`, `GeometryBridge`, Mapping Type Rules |
| `TransferFromXtf` | Import-Orchestrierung | `ImportSession` + `EventImporter` |
| `FromXtfRecordConverter` | IOM→PreparedStatement | `ObjectRowEncoder` + spezifische Row Encoder |
| `XtfidPool` | TID/SQL-ID-Auflösung | `IdentityMap` + `IdGenerator` |
| `TransferToXtf` | Export-Orchestrierung | `ExportSession` |
| `ToXtfRecordConverter` | SQL rows→IOM | `ObjectAssembler` |
| `DbNames` | System-/Metadatennamen | typisierte Metadata-/System-Constants |
| ehisqlgen `DbSchema` | relationales Schema-IR | `schema::Schema` |
| ehisqlgen Generator | Dialekt-DDL | `PostgresDialect`, `GeoPackageDialect` |

Diese Tabelle ist bewusst keine Portierungsanweisung. Sie zeigt, welche **fachliche Verantwortung** erhalten bleiben muss und wo die neue Architektur sie platziert.

## 2. Was Java ili2db architektonisch tatsächlich macht

Java ili2db besteht fachlich aus fünf grossen Schichten, auch wenn diese im Code nicht sauber getrennt sind:

1. **Modellinterpretation** – ili2c-Metamodell, Transferreihenfolge, Typauflösung, Generics.
2. **Objekt→relationales Mapping** – Vererbung, Secondary Tables, Structures, Rollen, Geometrien, Namensabbildung.
3. **Schemaerzeugung** – Aufbau eines DB-neutralen `DbSchema`, danach Dialekt-Generator.
4. **Transfer** – IOM-Objekte in mehrere Tabellenzeilen zerlegen und umgekehrt.
5. **Persistierte Mapping-Metadaten** – `T_ILI2DB_*`, damit spätere Exporte das ursprüngliche Mapping kennen.

Die zentrale Erkenntnis lautet: **Der DB-Treiber ist nicht der schwierige Teil.** PostgreSQL- und GeoPackage-spezifischer Code ist im Verhältnis zum Mapper klein.

## 3. `Viewable2TableMapper`: wichtiges Verhalten, problematische Kopplung

Die Java-Klasse entscheidet gleichzeitig:

- welche Vererbungsstrategie gilt,
- ob eine Assoziation lightweight und damit embedded ist,
- welche Viewables Tabellen bekommen,
- welche Attribute in Haupt- oder Secondary Tables liegen,
- wann eine zusätzliche Geometrie in eine Secondary Table wandert,
- wie BAG/LIST-artige Primitive gespeichert werden,
- ob Structures expandiert oder relational gespeichert werden,
- welche Transformation für Multi-Geometrien gilt,
- wie CRS-Varianten berücksichtigt werden.

Das Verhalten ist wertvoll; die Kopplung ist für einen neuen C++-Stack ungeeignet.

### Ableitung

MUST:

- Strategiewahl und IR-Aufbau trennen.
- Mapping in mehrere deterministische Pässe zerlegen.
- Backend-Fähigkeiten explizit als Input modellieren, statt in Attributlogik nach DB-Typ zu verzweigen.

Vorgeschlagene Pässe:

```text
ModelIndexPass
    ↓
InheritancePlanningPass
    ↓
ClassTablePlanningPass
    ↓
PropertyPlanningPass
    ↓
ReferencePlanningPass
    ↓
GeometryPlanningPass
    ↓
MetadataPlanningPass
    ↓
MappingValidationPass
```

Die Pässe sind intern. Öffentlich bleibt `MappingPlanner::plan()` die stabile API.

## 4. `ViewableWrapper`: semantisch nützlich, aber zu implizit

`ViewableWrapper` hält in Java gleichzeitig:

- SQL-Tabellenname,
- Basis-Wrapper,
- Haupt-/Secondary-Tabellenbeziehung,
- Spalten,
- Structure-Sonderzustand,
- OID-Information,
- „includes multiple types“.

Das ist effektiv ein implizites relationales IR.

### Ableitung

C++ verwendet stattdessen explizite Typen:

- `ClassMapping`
- `TableMapping`
- `SecondaryTableMapping` als `TableKind`, nicht als Wrapper-Unterklasse
- `InheritanceMapping`
- `OidMapping`
- `PropertyMapping`

Dadurch muss ein Exporter nicht indirekt aus Wrapperzuständen schliessen, wie ein Objekt zusammengesetzt ist.

## 5. `StructAttrPath`: notwendiges Konzept, neue Repräsentation

Java benötigt einen Pfad, um z.B. ein Attribut einer verschachtelten Structure oder ein expandiertes Element zu einer SQL-Spalte zuzuordnen.

Dieses Konzept wird übernommen, aber als stabiler Value Type:

```cpp
struct PropertyPathSegment {
    PropertyId property;
    std::optional<std::uint32_t> index;
    SegmentKind kind;
};

struct PropertyPath {
    std::vector<PropertyPathSegment> segments;
};
```

MUST:

- Pfadidentität basiert auf stabilen Property-IDs/FQNs, nicht auf Pointergleichheit.
- Pfad kann kanonisch serialisiert werden.
- Type-Discriminator innerhalb expandierter Structures wird als expliziter Segment-/ColumnSource-Typ dargestellt.

## 6. `NameMapping`: Verhalten übernehmen, Zustand explizit machen

Java ili2db optimiert Namen, kürzt, normalisiert, behandelt Kollisionen und persistiert die Zuordnung.

### Ableitung

C++ trennt:

- `NamingPolicy`: Regeln.
- `NameRegistry`: bereits belegte Namen und Ili↔SQL-Zuordnungen.
- `SqlIdentifierRules`: Backend-Limits und Quote-Regeln.

Der Mapping-Planner darf nie direkt Strings mit `_ref` oder Tabellenkürzungen zusammensetzen.

Der erste Kompatibilitäts-Profile SHOULD die Java-ähnliche optimierte Namensbildung unterstützen. Die Persistierung in `T_ILI2DB_CLASSNAME` und `T_ILI2DB_ATTRNAME` ist wichtiger als die exakte interne Java-Methode.

## 7. `TransferFromIli` / `FromIliRecordConverter`

Java baut ein DB-neutrales Schema in zwei Durchgängen auf:

- Durchgang 1: Tabellen deklarieren.
- Durchgang 2: Spalten, FKs, Indizes und Metainformationen ergänzen.

Zu den Systemspalten gehören u.a.:

- `T_Id`
- `T_Ili_Tid`
- `T_Type`
- `T_basket`
- `T_datasetname`
- `T_Seq`

Vererbungstabellen verwenden `T_Id` gleichzeitig als PK und FK auf die Basistabelle. Structure-/Collection-Tabellen benötigen Parent-Bezug und Reihenfolgeinformationen.

### Ableitung

C++ muss nicht dieselbe mutable Zwei-Pass-Erzeugung verwenden. Der Mapping-Planner erstellt zuerst ein vollständiges `RelationalModel`. Anschliessend erzeugt `SchemaLowerer` daraus ein vollständiges `schema::Schema`.

FK-Auflösung darf intern einen Declare/Resolve-Schritt verwenden, aber dieser ist ein Detail des Builders und nicht Teil des fachlichen Mappings.

## 8. `TransferFromXtf` / `FromXtfRecordConverter`

Java zeigt, welche Zustände ein echter Import benötigt:

- Transfer-/Basket-Kontext,
- Dataset und Basket-SQL-ID,
- OID→interne SQL-ID,
- vorbereitete Statements,
- Queue für Structures,
- verzögerte Referenzen,
- Vererbungstabellen mit identischem `T_Id`,
- Type-Discriminator,
- Geometry-Conversion,
- Sequenzwerte für geordnete Mehrfachwerte.

Die grosse Java-Orchestrierungsklasse enthält zusätzlich Update/Replace/Delete, Rundung, Übersetzung und Validatorpipeline.

### Ableitung

C++ zerlegt dies in:

- `ImportSession`
- `EventImporter`
- `ObjectRowEncoder`
- `IdentityMap`
- `DeferredReferenceQueue`
- `StatementCache`
- `ImportTransaction`

Nicht übernommen werden im ersten Profil:

- Validatorpipeline,
- Update/Replace/Delete,
- implizite Reparaturen,
- Rundungsfilter und implizites Arc-Stroking. Kreisbögen werden im Standardprofil verlustfrei erhalten; eine spätere Segmentierung ist eine explizite Kompatibilitätsfunktion.

## 9. Exportpfad

Java `ToXtfRecordConverter` und `TransferToXtf` zeigen eine wichtige Symmetrie:

- Klassen mit mehreren Vererbungstabellen müssen über gemeinsame `T_Id`-Werte rekonstruiert werden.
- `T_Type` bestimmt den konkreten Typ, wenn eine Tabelle mehrere Typen enthält.
- Structures/Collections werden nach `T_Seq` in XTF-Reihenfolge gebracht.
- Rollen/Referenzen müssen von SQL-IDs zurück auf Transfer-OIDs abgebildet werden.

### Ableitung

Importer und Exporter MUST exakt dasselbe `MappingCatalog` konsumieren.

Der Exporter darf keine „best effort“-Rekonstruktion allein aus Tabellen-/Spaltennamen durchführen.

## 10. Persistierte ili2db-Metadaten

Java definiert u.a.:

- `T_ILI2DB_MODEL`
- `T_ILI2DB_SETTINGS`
- `T_ILI2DB_INHERITANCE`
- `T_ILI2DB_CLASSNAME`
- `T_ILI2DB_ATTRNAME`
- `T_ILI2DB_TRAFO`
- `T_ILI2DB_COLUMN_PROP`
- `T_ILI2DB_TABLE_PROP`
- `T_ILI2DB_BASKET`
- `T_ILI2DB_DATASET`
- `T_ILI2DB_ENUM`
- weitere Import-/NLS-/Meta-Tabellen.

### Ableitung: initiales Kompatibilitätsset

MUST im produktiven Profil geschrieben/gelesen werden:

- MODEL
- SETTINGS
- INHERITANCE
- CLASSNAME
- ATTRNAME
- TRAFO
- COLUMN_PROP
- TABLE_PROP
- BASKET
- DATASET

ENUM wird implementiert, sobald Enum-Metadaten im entsprechenden Mapping-Meilenstein benötigt werden.

Später:

- IMPORT / IMPORT_BASKET / IMPORT_OBJECT
- META_ATTRS
- NLS

MUST NOT:

- eigene Mappinginformationen nur in Prozessspeicher halten.
- für Export voraussetzen, dass exakt dieselben CLI-Optionen erneut angegeben werden.

## 11. ehisqlgen

`ehisqlgen` bestätigt, dass ein kleines relationales Schema-IR genügt. Es kennt Typen, Tabellen, Spalten, Indizes, FKs und DB-spezifische Generatoren.

### Ableitung

Kein Port von ehisqlgen. Stattdessen ein kleiner C++-IR mit genau den benötigten Konzepten:

- `Schema`
- `Table`
- `Column`
- `DataType`
- `PrimaryKey`
- `ForeignKey`
- `UniqueConstraint`
- `CheckConstraint`
- `Index`
- `GeometryType`

PostgreSQL-Dialekt mappt u.a. Boolean, Timestamp, Date, Time, Decimal, `bigint`, `uuid`, Varchar/Text, Bytea und PostGIS-Geometrien. GeoPackage bekommt einen separaten Dialekt.

## 12. PostgreSQL-Backend

Die Java-spezifische PostgreSQL-Schicht ist vergleichsweise dünn. Hauptthemen:

- PostGIS-Erweiterung,
- Typmapping,
- Geometry-SRID/Dimension,
- GiST-Index,
- WKB/EWKB-Bindung.

### Ableitung

Das Backend ist kein Projektrisiko. Es kommt trotzdem erst nach Mapping- und Schema-IR, damit DB-Code nicht als Ersatz für ein unvollständiges Mapping missbraucht wird.

## 13. GeoPackage-Backend

GeoPackage ist mehr als SQLite:

- Initialisierung der GeoPackage-Systemtabellen.
- `gpkg_contents`.
- `gpkg_geometry_columns`.
- `gpkg_spatial_ref_sys`.
- GeoPackageBinary-Header vor WKB.
- optional RTree/Spatial Index.

Java registriert für RTree-Trigger Hilfsfunktionen wie `ST_IsEmpty`, `ST_MinX`, `ST_MaxX`, `ST_MinY`, `ST_MaxY`.

### Ableitung

MVP GeoPackage:

- gültige GeoPackage-Datei,
- korrekte Systemmetadaten,
- korrektes Geometry-BLOB,
- kein Spatial Index als Voraussetzung.

Spatial Index ist ein nachgelagerter, isolierter Ausbau.

## 14. `ilic-fork`

Das aktuelle Metamodell liefert bereits die fachlich relevanten Informationen:

- Model/Topic/Package,
- Class-Kind Structure/Class/View/Association,
- `Super`/`Sub`, Abstract/Final/Generic,
- Attributes und Roles,
- Multiplicity,
- `MultiValue`, Ordered,
- ReferenceType/External,
- Role Strongness Assoc/Aggr/Comp,
- OID-Domain,
- Typfamilien inklusive Geometrie und 2.4-Konstrukten.

### Ableitung

Initial **keine Änderung an ilic-fork**. `ModelView` adaptiert `MetaModelStore` lokal.

## 15. `iox-cpp`

`iox-cpp` bietet:

- model-aware XTF Reader/Writer,
- Eventmodell,
- IOM-Objekte,
- `IlicModelIndex` für Transferproperties und Property-Metadaten,
- IOM→WKB-Geometriekonversion.

### Ableitung

Initial **keine Änderung an iox-cpp**.

Für Export implementiert `ili2db-cpp` einen lokalen WKB→IOM-Decoder. Wenn dieser stabil und auch für andere iox-Consumer sinnvoll ist, kann er später additiv nach `iox-cpp` verschoben werden.

## 16. Schlussfolgerung aus der Upstream-Analyse

Die neue Architektur soll Java ili2db an drei Stellen bewusst **nicht** kopieren:

1. keine grosse, zustandsreiche `Viewable2TableMapper`-Klasse,
2. keine Vermischung von Mapping und JDBC/Prepared-Statement-Erzeugung,
3. keine Rekonstruktion von Mappingwissen über verteilte Wrapper/Trafo-Zustände.

Stattdessen:

```text
kompiliertes Modell
      ↓
wertorientierter ModelView
      ↓
deterministischer Planner
      ↓
unveränderliches RelationalModel
      ↓
┌─────────────┬─────────────┬─────────────┐
│ Schema      │ Import      │ Export      │
└─────────────┴─────────────┴─────────────┘
```
