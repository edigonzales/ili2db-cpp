# 05 – Datenbank-Backends und Schema-IR

## 1. Grundsatz

PostgreSQL und GeoPackage teilen:

- denselben `RelationalModel`,
- denselben MappingCatalog,
- dieselbe Transferlogik,
- dieselben Value-/Geometry-Bridges.

Sie unterscheiden sich in:

- physischem SQL-Typmapping,
- DDL,
- Bind-/Select-Ausdrücken für Geometrie,
- ID-Erzeugung,
- GeoPackage-Systemmetadaten.

## 2. Schema-IR

Namespace `ili2db::schema`.

```cpp
struct Schema final {
    std::optional<std::string> name;
    std::vector<Table> tables;
    std::vector<Sequence> sequences;
};

struct Table final {
    TableId id;
    SqlIdentifier name;
    std::vector<Column> columns;
    PrimaryKey primaryKey;
    std::vector<ForeignKey> foreignKeys;
    std::vector<UniqueConstraint> uniques;
    std::vector<CheckConstraint> checks;
    std::vector<Index> indexes;
    std::optional<std::string> comment;
};
```

### 2.1 `DataType`

Vorgeschlagene Variantentypen:

```text
Boolean
Int32
Int64
Decimal(precision, scale)
Double
Varchar(length)
Text
Uuid
Date
Time
Timestamp
Binary
Xml
Json
Geometry(kind, dimension, srid)
```

`Json` ist im IR vorhanden, aber kein Default-Storage für INTERLIS-Collections im MVP.

## 3. `SchemaLowerer`

```cpp
class SchemaLowerer final {
public:
    schema::Schema lower(
        const mapping::RelationalModel&,
        const mapping::BackendCapabilities&) const;
};
```

Aufgaben:

- Mapping-Spaltentyp → physischer logischer Schema-Typ.
- PK/FKs.
- Indizes.
- Metadata-Tabellen aus `MetadataPlan`.

Nicht Aufgabe:

- SQL-Strings erzeugen.

## 4. `SqlDialect`

```cpp
class SqlDialect {
public:
    virtual ~SqlDialect() = default;
    virtual std::vector<SqlStatement> createSchema(
        const schema::Schema&) const = 0;
    virtual std::string quoteIdentifier(std::string_view) const = 0;
    virtual std::string placeholder(std::size_t index) const = 0;
};
```

Spezialisierte Runtime-SQL-Builder dürfen separat existieren:

- `InsertSqlBuilder`
- `SelectSqlBuilder`
- `UpdateReferenceSqlBuilder`

## 5. PostgreSQL/PostGIS

### 5.1 Abhängigkeit

MUST:

- libpq direkt oder eine sehr dünne selbst kontrollierte RAII-Hülle verwenden.
- keine grosse ORM/DB-Framework-Abhängigkeit.

### 5.2 Connection

```cpp
class PgConnection final : public db::Connection {
public:
    explicit PgConnection(PgConnectionOptions);
    std::unique_ptr<db::Transaction> beginTransaction() override;
    void execute(std::string_view sql) override;
    std::unique_ptr<db::PreparedStatement> prepare(...) override;
    std::unique_ptr<db::RowCursor> query(...) override;
};
```

`PgConnectionOptions` enthält URI oder host/database/user sowie SSL-Optionen. Passwort nicht loggen.

### 5.3 Schema

MVP SHOULD:

- Schema explizit anlegen, falls konfiguriert.
- `CREATE EXTENSION IF NOT EXISTS postgis` nur mit expliziter Option oder wenn Berechtigung erwartet wird.
- ansonsten PostGIS-Verfügbarkeit prüfen und verständlich fehlschlagen.

UUID-Extension ist nicht nötig, wenn UUIDs clientseitig/über native UUID-Werte geschrieben werden.

### 5.4 Typmapping

PostGIS unterstützt SQL/MM-Kurventypen. Das MVP nutzt diese Fähigkeit und linearisiert INTERLIS-Kreisbögen **nicht** standardmässig.

| Schema IR | PostgreSQL |
|---|---|
| Boolean | `boolean` |
| Int32 | `integer` |
| Int64 | `bigint` |
| Decimal | `numeric(p,s)` |
| Double | `double precision` |
| Varchar | `varchar(n)` |
| Text | `text` |
| Uuid | `uuid` |
| Date | `date` |
| Time | `time` |
| Timestamp | `timestamp` oder `timestamptz` nur wenn Transfersemantik dies verlangt |
| Binary | `bytea` |
| Xml | `xml` oder `text` profile-abhängig |
| Geometry | `geometry(TYPE[Z], SRID)` |

### 5.5 Geometry Insert

Für lineare Geometrien kann ein WKB-basierter Pfad verwendet werden. Für Kurven muss der gewählte Binary-/Text-Pfad die SQL/MM-Typen `CIRCULARSTRING`, `COMPOUNDCURVE`, `CURVEPOLYGON`, `MULTICURVE` und `MULTISURFACE` verlustfrei erhalten. Zulässig sind z.B. Extended-WKB/EWKB oder ein sauber parametrisierter EWKT-Pfad; der Vertrag wird durch Roundtrip-Tests festgelegt.

MUST:

- SRID im Mapping und im gespeicherten Geometry-Wert übereinstimmen.
- ein gemischter INTERLIS-Polyline aus Geraden und Bögen wird als `COMPOUNDCURVE` gespeichert; ein reiner gerader Polyline darf zur Schema-Kompatibilität ebenfalls als CompoundCurve-Komponente repräsentiert werden, wenn das Mapping für diesen INTERLIS-Typ Kurven zulässt.
- Surface/Area-Ringe mit Bögen werden als `CURVEPOLYGON` abgebildet.
- kein implizites Stroking.

### 5.6 Geometry Select

Empfohlen:

```text
ST_AsEWKB(column)
```

Decoder muss EWKB-SRID-/Z-Flags akzeptieren oder Query normalisiert auf WKB plus separate SRID.

Ein klarer interner Vertrag ist vorzuziehen:

```cpp
struct DbGeometry {
    std::vector<std::uint8_t> wkb;
    int srid;
};
```

### 5.7 Spatial Index

MVP SHOULD PostGIS-GiST-Indizes für Geometry-Columns optional erzeugen.

Default darf `on` sein, wenn Java-Oracle-Profil dies vorsieht; Mappingsemantik darf nicht vom Index abhängen.

## 6. GeoPackage

### 6.1 Abhängigkeit

- SQLite3 C API.
- keine SpatiaLite-Pflicht.
- keine GEOS-Pflicht.

### 6.2 Dateiinitialisierung

`GeoPackageInitializer::initialize()` MUST eine standardskonforme neue Datei erzeugen bzw. eine bestehende Datei prüfen.

Benötigte Kernstrukturen:

- `gpkg_spatial_ref_sys`
- `gpkg_contents`
- `gpkg_geometry_columns`

Weitere Standardtabellen nach GeoPackage-Version, soweit verpflichtend.

MUST:

- `PRAGMA application_id` und `user_version` gemäss gewählter GeoPackage-Version korrekt setzen, sofern Standard dies verlangt.
- fremde bestehende Nicht-GeoPackage-SQLite-Datei nicht stillschweigend überschreiben.

### 6.3 GeoPackage-Version

Der konkrete Mindeststandard wird bei Implementierung gegen den dann verwendeten OGC-Standard fixiert. Ziel: aktueller verbreiteter 1.3/1.4-kompatibler Kern.

Die standardisierte **GeoPackage Non-Linear Geometry Types Extension** ist für das MVP ausdrücklich Bestandteil des unterstützten Profils, weil sie `CIRCULARSTRING`, `COMPOUNDCURVE`, `CURVEPOLYGON`, `MULTICURVE` und `MULTISURFACE` definiert. Das ist keine proprietäre Erweiterung.

Die Implementierung darf diese Versionsdetails nicht aus Java ili2gpkg kopieren, sondern muss sich am GeoPackage-Standard orientieren.

### 6.4 Geometry Blob

```cpp
class GeoPackageGeometryCodec final {
public:
    std::vector<std::uint8_t> encode(
        ByteView wkb,
        int srsId,
        const Envelope* envelope = nullptr) const;

    DecodedGeoPackageGeometry decode(ByteView blob) const;
};
```

`DecodedGeoPackageGeometry` enthält:

- SRS ID,
- Empty-Flag,
- Byte Order,
- optional Envelope,
- WKB-View/Bytes.

MUST:

- Magic `GP`, Version, Flags, SRS und Envelope korrekt behandeln.
- Header-Längen strikt validieren.
- Core-WKB und die standardisierten nicht-linearen Geometry-Type-Codes der GeoPackage-Erweiterung lesen/schreiben.
- bei Nutzung eines nicht-linearen Typs den korrekten `gpkg_geom_<TYPE>`-Eintrag in `gpkg_extensions` erzeugen.
- malformed blobs mit `GeometryError` ablehnen.

### 6.5 Geometry-Metadaten

Für jede Feature Table:

- `gpkg_contents.data_type = 'features'`.
- Eintrag in `gpkg_geometry_columns`.
- Geometry type, Z/M und SRS korrekt.

Tabellen ohne Geometrie:

- `attributes` oder kompatible Inhaltsklassifikation.

### 6.6 Mehrere Geometry-Attribute

Erster Profile:

- ein Feature-Geometry-Feld pro GeoPackage Feature Table.
- weitere INTERLIS Geometry-Properties in Secondary Tables.

Das ist eine bewusste Konservativitätsregel, auch wenn spätere/konkrete GeoPackage-Interpretationen mehr zulassen könnten.

### 6.7 Spatial Index

Nicht Voraussetzung für MVP.

Später:

```cpp
class GeoPackageRTreeManager final {
public:
    void createIndex(...);
    void rebuildIndex(...);
};
```

Wenn Trigger SQL-Hilfsfunktionen benötigen, werden diese lokal in der SQLite-Connection registriert. Java zeigt dieses Muster mit Min/Max/IsEmpty-Funktionen, aber C++ soll es unabhängig implementieren.

## 7. Metadata Repository

Namespace `ili2db::metadata`.

```cpp
class MetadataRepository final {
public:
    void writeNewSchema(
        db::Connection&,
        const mapping::MappingCatalog&,
        const ModelSources&);

    mapping::MappingCatalog readMapping(
        db::Connection&,
        const model::ModelView&);

    std::vector<StoredModelSource> readModelSources(db::Connection&);
    std::vector<DatasetRecord> datasets(db::Connection&);
    std::vector<BasketRecord> baskets(db::Connection&, DatasetId);
};
```

Intern darf es pro Tabellenfamilie Reader/Writer geben.

## 8. `T_ILI2DB_MODEL`

MUST:

- benötigte Modellnamen und Inhalte speichern, soweit lizenz-/quellseitig verfügbar.
- INTERLIS-Version speichern.
- Export aus bestehender DB soll ohne externe Modellpfade möglich sein, wenn MODEL-Inhalte vollständig vorhanden sind.

Falls Modellinhalt nicht persistiert werden darf/kann:

- klarer Verweis/Name plus externe Modellauflösung erforderlich.

## 9. SETTINGS / TRAFO

MUST:

- Mapping-Profilkennung speichern.
- Geometry-Storage-Modus (`PreserveCurves` standardmässig; optional später `Stroke`) und relevante Mappingoptionen speichern.
- Namens-/Vererbungsstrategie so persistieren, dass Export reproduzierbar ist.

Eigene Tags dürfen unter einem klaren Namespace, z.B. `ch.interlis.ili2db.cpp.*`, gespeichert werden, **nur** wenn Java unbekannte Settings toleriert. Java-Interoperabilitätstests müssen dies beweisen.

MVP soll zusätzliche proprietäre Informationen minimieren.

## 10. CLASSNAME / ATTRNAME

MUST:

- endgültige SQL-Namen persistieren.
- Reader muss Java-erzeugte Einträge des unterstützten Profils verstehen.
- Writer muss Einträge so schreiben, dass Java sie für die unterstützten Fälle akzeptiert.

## 11. INHERITANCE

MUST:

- Klassenhierarchie in kompatibler Form persistieren.
- `MappingCatalog` prüft, ob DB-Metadaten und kompiliertes Modell zusammenpassen.

## 12. TABLE_PROP / COLUMN_PROP

Diese Tabellen transportieren wichtige physische Mappinginformationen, u.a. FKs/Geometry-/OID-bezogene Eigenschaften.

MUST:

- nur die Tags implementieren, die für den unterstützten Profile nötig sind.
- unbekannte Tags beim Lesen nicht zerstören.
- unbekannte, aber mappingrelevante Tags führen zu `UnsupportedMappingProfile`, wenn ihre Missachtung Datenverlust verursachen könnte.

## 13. Schema-Inspektion

Integrationstests dürfen nicht nur DDL-Strings vergleichen.

Backend-spezifische `SchemaInspector`s lesen den tatsächlich erstellten Zustand:

```cpp
class SchemaInspector {
public:
    virtual IntrospectedSchema inspect(db::Connection&) const = 0;
};
```

Verglichen werden:

- Tables,
- Columns/Types/Nullability,
- PK/FK,
- Indices,
- Geometry metadata,
- ili2db metadata rows.

## 14. Migrationen

MVP unterstützt nur neues Schema.

Wenn Zieltabellen bereits existieren:

- ohne expliziten `--allow-existing-compatible-schema` Fehler.
- mit Option zuerst Metadata/Schema-Kompatibilität prüfen.
- keine automatische ALTER-Migration im ersten Release.
