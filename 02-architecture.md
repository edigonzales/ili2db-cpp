# 02 – Zielarchitektur

## 1. Modulübersicht

```text
                     ┌────────────────────┐
                     │     ilic::core     │
                     │ MetaModelStore     │
                     └─────────┬──────────┘
                               │
                               ▼
                  ┌────────────────────────┐
                  │ ili2db::model          │
                  │ ModelView              │
                  │ ResolvedModelContext   │
                  └────────────┬───────────┘
                               │
                               ▼
                  ┌────────────────────────┐
                  │ ili2db::mapping        │
                  │ MappingPlanner         │
                  │ RelationalModel        │
                  │ Naming                 │
                  └───────┬────────┬───────┘
                          │        │
                ┌─────────┘        └─────────┐
                ▼                            ▼
      ┌──────────────────┐         ┌────────────────────┐
      │ ili2db::schema   │         │ ili2db::transfer   │
      │ SchemaLowerer    │         │ Import / Export    │
      │ Schema IR        │         │ IOM ↔ rows         │
      └────────┬─────────┘         └─────────┬──────────┘
               │                             │
               ├─────────────┬───────────────┤
               ▼             ▼               ▼
        PostgreSQL       GeoPackage        iox-cpp
        + PostGIS         + SQLite       XTF Reader/Writer
```

## 2. CMake-Targets

MUST vorgesehen werden:

```text
ili2db::core
ili2db::model
ili2db::mapping
ili2db::schema
ili2db::metadata
ili2db::db
ili2db::transfer
ili2db::postgres
ili2db::gpkg
ili2db::cli
```

Physische Library-Targets dürfen zusammengelegt werden, solange die logischen Dependency-Regeln testbar bleiben. Für die Anfangsphase sind weniger statische Libraries akzeptabel, wenn Include-Boundaries trotzdem eingehalten werden.

## 3. Dependency-Regeln

### 3.1 Erlaubte Abhängigkeiten

```text
core          → STL
model         → core, ilic::core, optional read-only iox::ilic helpers
mapping       → core, model
schema        → core, mapping
metadata      → core, mapping, schema, db
transfer      → core, model, mapping, db, iox::ilic, iox::geometry
postgres      → core, schema, metadata, transfer, db, libpq
gpkg          → core, schema, metadata, transfer, db, sqlite3
cli           → alle öffentlichen Facades
```

`metadata` oben ist als `metadata` zu lesen.

### 3.2 Verbotene Abhängigkeiten

MUST NOT:

- `mapping → libpq`
- `mapping → sqlite3`
- `mapping → iox::Reader` oder XTF-Dateien
- `schema → MetaModelStore`
- `postgres → GeoPackage`
- `gpkg → PostgreSQL`
- `model → DB`

`mapping` darf nur das abstrahierte Modell sehen, nicht DB-Verbindungen oder Transferereignisse.

## 4. Datenmodelle und Lifetimes

### 4.1 `ModelView`

`ModelView` besitzt das ilic-Metamodell nicht. Die zugehörige `MetaModelStore`-Instanz muss länger leben als `ModelView`.

Öffentlich werden jedoch keine besitzenden oder langlebigen Metamodell-Rohpointer verteilt. Consumer erhalten:

- stabile IDs,
- FQNs,
- kleine Value Objects.

Intern darf `ModelView` für Lookup-Zwecke non-owning Pointer indizieren.

### 4.2 `RelationalModel`

Nach `MappingPlanner::plan()` ist das Ergebnis logisch unveränderlich.

MUST:

- alle Tabellen- und Spaltenbeziehungen über IDs darstellen,
- alle Property-Abbildungen vollständig enthalten,
- alle für Import und Export nötigen Informationen enthalten,
- kanonisch serialisierbar sein,
- sich selbst durch `MappingValidator` prüfen lassen.

MUST NOT:

- Pointer auf temporäre Planner-Objekte enthalten.
- Backend-Connection-Handles enthalten.
- Prepared Statements enthalten.

### 4.3 `MappingCatalog`

Beim Arbeiten mit einer bestehenden Datenbank wird die persistierte Mappinginformation eingelesen und zu einem `MappingCatalog` rekonstruiert.

```text
Neues Schema:
MetaModelStore → MappingPlanner → RelationalModel → MetadataWriter

Bestehendes Schema:
DB metadata + model → MetadataReader → MappingCatalog
```

`RelationalModel` beschreibt einen neu geplanten Zustand. `MappingCatalog` ist die für Runtime-Transfer benötigte, persistierbare Sicht. Für ein neu erstelltes Schema wird ein `MappingCatalog` direkt aus `RelationalModel` erzeugt.

## 5. Modellschicht

Namespace: `ili2db::model`

Verantwortung:

- ilic-Metamodell in stabile Queries übersetzen.
- Transferklassen und Transferproperties liefern.
- Typalias-/Vererbungsauflösung zentralisieren.
- Multiplicity, OID, Rollen und Geometrie als Value Objects liefern.
- keine Mappingstrategie wählen.

Wesentliche Typen:

```text
ModelView
ModelId
TopicId
ClassId
PropertyId
DomainId
ClassInfo
PropertyInfo
ResolvedType
Multiplicity
OidInfo
ReferenceInfo
GeometryInfo
GenericBindingSet
```

## 6. Mappingschicht

Namespace: `ili2db::mapping`

Verantwortung:

- INTERLIS-Semantik in relationales Mapping übersetzen.
- Naming deterministisch festlegen.
- Vererbung und Tabellenketten planen.
- Structures/Collections planen.
- Rollen und Referenzen planen.
- Geometrie-Storage planen.
- Metadata-Plan erzeugen.

Wesentliche Typen:

```text
MappingOptions
BackendCapabilities
MappingPlanner
RelationalModel
ClassMapping
TableMapping
ColumnMapping
PropertyMapping
PropertyPath
InheritanceMapping
ReferenceMapping
GeometryMapping
CollectionMapping
OidMapping
MetadataPlan
NameRegistry
NamingPolicy
MappingValidator
```

## 7. Schema-Schicht

Namespace: `ili2db::schema`

Verantwortung:

- `RelationalModel` plus BackendCapabilities in physisches DB-Schema absenken.
- SQL-Datentypen modellieren.
- Constraints und Indizes modellieren.
- DDL über Dialekte ausgeben.

Das Schema-IR darf INTERLIS nicht kennen. Eine `schema::Column` kennt keine `AttrOrParam`.

Wesentliche Typen:

```text
Schema
Table
Column
DataType
GeometryType
PrimaryKey
ForeignKey
UniqueConstraint
CheckConstraint
Index
SchemaLowerer
SqlDialect
SqlStatement
```

## 8. DB-Schicht

Namespace: `ili2db::db`

Die DB-Schicht ist eine minimale Ausführungsabstraktion, kein SQL-Generator.

```cpp
class Connection {
public:
    virtual ~Connection() = default;
    virtual std::unique_ptr<Transaction> beginTransaction() = 0;
    virtual void execute(std::string_view sql) = 0;
    virtual std::unique_ptr<PreparedStatement> prepare(
        std::string_view name,
        std::string_view sql) = 0;
    virtual std::unique_ptr<RowCursor> query(
        std::string_view sql,
        const std::vector<DbValue>& params) = 0;
};
```

Backend-spezifische Optionen gehören nicht in das Interface. Dafür existieren konkrete Connection-Konfigurationen.

## 9. Transfer-Schicht

Namespace: `ili2db::transfer`

### Import

```text
IlicXtfReader
     ↓ events
EventImporter
     ↓ object context
ObjectRowEncoder
     ↓ RowMutation[]
StatementCache / DB
```

### Export

```text
DB query plan
     ↓ rows
ObjectAssembler
     ↓ IomObject / events
IlicXtfWriter
```

MUST:

- I/O streamend halten.
- nicht den gesamten Transfer im RAM halten.
- nur Referenz-/Identity-Zustand und notwendige verzögerte Mutationen halten.

## 10. Backend-Capabilities

Damit der Mapping-Core DB-neutral bleibt, aber physische Grenzen kennt:

```cpp
struct BackendCapabilities final {
    std::size_t maxIdentifierLength;
    bool supportsMultipleGeometryColumns;
    bool supportsNativeUuid;
    bool supportsArrays;
    bool supportsJson;
    bool supportsDeferrableForeignKeys;
    bool supportsCurvedGeometry;
};
```

Der erste Mapping-Profile SHOULD Arrays/JSON nicht als primären Storage verwenden, selbst wenn PostgreSQL sie unterstützt. So bleibt das fachliche Mapping zwischen PostgreSQL und GeoPackage möglichst ähnlich.

Beispiel:

```text
PostgreSQL:
  multiple geometry columns = true
  native UUID = true
  curved geometry = true (aber Profile strokt Arcs zunächst)

GeoPackage:
  mehrere Geometry-Attribute werden im kompatiblen Profile konservativ
  über Secondary Tables abgebildet
  native UUID = false
```

## 11. Public Facade

Die Bibliothek soll nicht verlangen, dass CLI oder andere Consumer alle Subsysteme selbst verdrahten.

Namespace: `ili2db`

```cpp
class Engine final {
public:
    explicit Engine(EngineDependencies dependencies);

    MappingCatalog plan(const CompileResult&, const CreateOptions&) const;
    void createSchema(const CreateRequest&);
    ImportReport importXtf(const ImportRequest&);
    ExportReport exportXtf(const ExportRequest&);
};
```

Die konkrete Signatur darf während Phase 0–2 noch angepasst werden. Ab Phase 6 wird die Facade als Public API behandelt.

## 12. CLI

Die Benutzerprogramme sind native lokale Executables. PostgreSQL/PostGIS darf für Entwicklung und Tests in Docker laufen; **`ili2pg` selbst läuft dabei auf dem Host und nicht im Container**.

Primäre Benutzeroberfläche:

```text
ili2pg version
ili2pg doctor
ili2pg inspect-model --model A.ili [...]
ili2pg inspect-mapping --model A.ili [...]
ili2pg create-schema --dbhost localhost --dbport <mapped-port> ...
ili2pg import --dbhost localhost --dbport <mapped-port> ... data.xtf
ili2pg export --dbhost localhost --dbport <mapped-port> ... out.xtf

ili2gpkg version
ili2gpkg create-schema --dbfile data.gpkg ...
ili2gpkg import --dbfile data.gpkg ... data.xtf
ili2gpkg export --dbfile data.gpkg ... out.xtf
```

Ein gemeinsames `ili2db`-Executable MAY zusätzlich als Entwickler-/Unified-Frontend existieren. Es ist jedoch **kein Ersatz** für das lokal installier- und ausführbare `ili2pg` bzw. `ili2gpkg`. Die Backend-spezifischen Executables sind dünne Frontends über dieselbe `Engine`; sie dürfen keine eigene Mappinglogik enthalten.

CLI-Regeln:

- keine 1:1-Nachbildung aller historischen ili2db-Flags.
- Profile-basierte Optionen bevorzugen.
- vertraute Java-ili2pg-Operationsnamen MAY als Alias angeboten werden (`--schemaimport`, `--import`, `--export`), sofern keine zweite Implementierung entsteht.
- Passwörter dürfen via Environment/Secret-Mechanismus geliefert werden.
- `inspect-*` muss ohne Datenbank funktionieren.
- lokale Installation und Ausführung auf Linux, macOS arm64 und Windows x64 ist ein Release-Kriterium.
- Docker ist für die PostgreSQL/PostGIS-**Datenbank**, nicht für das Benutzerprogramm, die Standard-Dev-/Testumgebung.

## 13. Fehlerarchitektur

```cpp
enum class ErrorCode {
    InvalidModel,
    UnsupportedFeature,
    UnsupportedMappingProfile,
    MappingInvariantViolation,
    MetadataMismatch,
    SchemaError,
    DatabaseError,
    TransferError,
    ReferenceResolutionError,
    GeometryError
};

class Ili2dbError : public std::runtime_error {
public:
    ErrorCode code() const noexcept;
    const ErrorContext& context() const noexcept;
};
```

`ErrorContext` SHOULD Felder für Model/Topic/Class/Property/Basket/OID/Table/Column enthalten.

Keine Fehlertexte aus DB-Treibern ungefiltert als einziges Diagnosemittel ausgeben.

## 14. Determinismus

MUST:

- Klassen werden nach stabiler Modell-/Transferreihenfolge verarbeitet.
- Kollisionen werden deterministisch aufgelöst.
- Mapping JSON hat kanonische Reihenfolge.
- DDL hat stabile Tabellen-/Spaltenreihenfolge.
- Import darf DB-interne IDs sequenziell vergeben; XTF-Semantik darf davon nicht abhängen.

## 15. Threading

MVP:

- eine Import-Session ist single-threaded.
- eine Export-Session ist single-threaded.
- mehrere unabhängige Sessions dürfen parallel laufen, solange DB und Compiler dies erlauben.

Keine parallele Objektverarbeitung in den frühen Phasen; Referenz-, Reihenfolge- und Transaction-Komplexität überwiegt den Nutzen.
