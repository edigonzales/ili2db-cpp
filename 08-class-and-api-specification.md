# 08 – Klassen- und API-Spezifikation

## 1. Zweck

Dieses Dokument beschreibt die vorgeschlagene C++-Struktur bis auf Klassen- und Methodenlevel. Die Signaturen sind **normative Zielrichtung**, aber kleinere C++-Ergonomieänderungen sind innerhalb einer Phase zulässig, solange Verantwortlichkeiten und Abhängigkeitsgrenzen erhalten bleiben.

Public API wird ab Phase 6 stabilisiert. Interne Planner-Pässe dürfen davor refaktoriert werden.

---

# A. Core

Namespace: `ili2db`

## 2. Fehler

```cpp
enum class ErrorCode {
    InvalidArgument,
    InvalidModel,
    UnsupportedFeature,
    UnsupportedMappingProfile,
    MappingInvariantViolation,
    MetadataMissing,
    MetadataMismatch,
    SchemaMismatch,
    DatabaseError,
    TransferError,
    ReferenceResolutionError,
    GeometryError
};

struct ErrorContext final {
    std::optional<std::string> model;
    std::optional<std::string> topic;
    std::optional<std::string> classFqn;
    std::optional<std::string> propertyFqn;
    std::optional<std::string> basketId;
    std::optional<std::string> iliTid;
    std::optional<std::string> table;
    std::optional<std::string> column;
    std::optional<std::string> source;
    std::optional<std::uint64_t> line;
    std::optional<std::uint64_t> columnNumber;
};

class Ili2dbError final : public std::runtime_error {
public:
    Ili2dbError(ErrorCode code, std::string message, ErrorContext = {});
    ErrorCode code() const noexcept;
    const ErrorContext& context() const noexcept;
};
```

MUST:

- keine fachlichen Fehler nur via `assert` behandeln.
- Assertions nur für echte Programmierinvarianten verwenden.

## 3. Byte-/Value-Hilfstypen

```cpp
using Bytes = std::vector<std::uint8_t>;

struct Uuid final {
    std::array<std::uint8_t, 16> bytes;
    static Uuid parse(std::string_view);
    std::string toString() const;
};
```

---

# B. Model Adapter

Namespace: `ili2db::model`

## 4. Stabile IDs

IDs SHOULD intern einen kanonischen FQN-String oder einen indexierten Handle verwenden. Sie müssen hashbar und serialisierbar sein.

```cpp
struct ModelId final { std::string value; };
struct TopicId final { std::string value; };
struct ClassId final { std::string value; };
struct PropertyId final { std::string value; };
struct DomainId final { std::string value; };
```

Falls Performance später einen Integer-Index verlangt, bleibt `qualifiedName()` weiterhin stabil verfügbar.

## 5. `Multiplicity`

```cpp
struct Multiplicity final {
    std::uint64_t min = 0;
    std::optional<std::uint64_t> max;

    bool isSingleValued() const noexcept;
    bool isOptional() const noexcept;
    bool isUnbounded() const noexcept;
};
```

## 6. Klassentypen

```cpp
enum class ClassKind {
    Class,
    Structure,
    Association,
    View
};

enum class RoleStrongness {
    Association,
    Aggregation,
    Composition
};
```

## 7. Typmodell

```cpp
enum class ScalarKind {
    Boolean,
    Integer,
    Decimal,
    Double,
    Text,
    Formatted,
    Enumeration,
    Uuid,
    Xml,
    Binary,
    Unknown
};

enum class GeometryKind {
    Coord,
    MultiCoord,
    Polyline,
    DirectedPolyline,
    MultiPolyline,
    Surface,
    Area,
    MultiSurface,
    MultiArea
};
```

```cpp
struct ScalarTypeInfo final {
    ScalarKind kind;
    std::optional<std::uint32_t> maxLength;
    std::optional<std::int64_t> minInteger;
    std::optional<std::int64_t> maxInteger;
    std::optional<std::uint32_t> precision;
    std::optional<std::uint32_t> scale;
    std::optional<DomainId> domain;
    std::string interlisTypeName;
};

struct GeometryInfo final {
    GeometryKind kind;
    int dimension = 2;
    std::optional<DomainId> coordinateDomain;
    std::optional<double> maxOverlap;
    bool hasArcs = false;
    bool hasCustomLineForms = false;
    bool hasLineAttributes = false;
};

struct ReferenceInfo final {
    bool external = false;
    bool embedded = false;
    bool ordered = false;
    RoleStrongness strongness = RoleStrongness::Association;
    std::vector<ClassId> targetClasses;
};

struct StructureTypeInfo final {
    ClassId structureClass;
};

struct CrsInfo final {
    std::string authority;
    int code = 0;
    std::optional<DomainId> coordinateDomain;
};

struct GenericBindingSet final {
    std::map<DomainId, DomainId> domainBindings;
};

struct ResolvedType;

struct CollectionTypeInfo final {
    bool ordered = false;
    Multiplicity multiplicity;
    std::shared_ptr<const ResolvedType> elementType;
};

struct ResolvedType final {
    std::variant<
        ScalarTypeInfo,
        GeometryInfo,
        ReferenceInfo,
        StructureTypeInfo,
        CollectionTypeInfo> value;
};
```

Die rekursive `shared_ptr`-Verwendung ist hier ein immutable Type-Tree und kein unklarer Runtime-Ownership-Mechanismus. Alternativ darf die Implementierung einen internen `TypeId`-Pool verwenden.

## 8. `ClassInfo`

```cpp
struct ClassInfo final {
    ClassId id;
    ModelId model;
    std::optional<TopicId> topic;
    std::string name;
    std::string qualifiedName;
    ClassKind kind;
    bool abstract = false;
    bool final = false;
    bool generic = false;
    std::optional<ClassId> baseClass;
    std::vector<ClassId> directSubclasses;
    std::optional<DomainId> oidDomain;
    bool noOid = false;
};
```

## 9. `PropertyInfo`

```cpp
enum class PropertyKind {
    Attribute,
    Role
};

struct PropertyInfo final {
    PropertyId id;
    ClassId owner;
    std::string name;
    std::string qualifiedName;
    PropertyKind kind;
    bool transient = false;
    bool mandatory = false;
    Multiplicity multiplicity;
    ResolvedType type;
};
```

## 10. `ModelView`

```cpp
class ModelView final {
public:
    explicit ModelView(const metamodel::MetaModelStore& store);

    std::vector<ModelId> models() const;
    std::vector<TopicId> topics(ModelId) const;
    std::vector<ClassId> classes() const;
    std::vector<ClassId> transferableClasses() const;

    ClassInfo classInfo(ClassId) const;
    PropertyInfo propertyInfo(PropertyId) const;

    std::vector<PropertyId> declaredProperties(ClassId) const;
    std::vector<PropertyId> transferProperties(ClassId) const;

    std::vector<ClassId> inheritanceChain(ClassId) const;
    bool isSubclassOf(ClassId child, ClassId base) const;

    std::vector<ClassId> concreteReferenceTargets(PropertyId) const;

    std::optional<CrsInfo> crs(PropertyId,
                               const GenericBindingSet& = {}) const;

    std::optional<ClassId> findClass(std::string_view qualifiedName) const;
    std::optional<PropertyId> findProperty(ClassId,
                                           std::string_view name) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
```

### Anforderungen

- `transferProperties()` enthält geerbte transferrelevante Properties in normativer Transferreihenfolge.
- transiente Properties werden entweder ausgeschlossen oder explizit markiert; für Mapping wird ausgeschlossen.
- `concreteReferenceTargets()` expandiert abstrakte Basisklassen in zulässige konkrete Ziele.
- ModelView darf `iox::ilic::IlicModelIndex` intern verwenden, aber Public API darf davon unabhängig bleiben.

---

# C. Mapping

Namespace: `ili2db::mapping`

## 11. `MappingOptions`

```cpp
enum class InheritanceProfile {
    Smart2V1
};

enum class ArcStorage {
    PreserveCurves,
    Stroke // explicit compatibility mode; implementation MAY follow after MVP
};

struct MappingOptions final {
    std::string profile = "ili2db-smart2-v1";
    InheritanceProfile inheritance = InheritanceProfile::Smart2V1;
    ArcStorage arcs = ArcStorage::PreserveCurves;
    std::optional<double> arcTolerance; // only meaningful for Stroke
    bool createForeignKeys = true;
    bool createForeignKeyIndexes = true;
    bool persistBasket = true;
    bool persistDataset = true;
    bool persistTransferIds = true;
    std::optional<CrsBinding> defaultCrs;
    NamingOptions naming;
};
```

Keine Flags für noch nicht unterstützte Java-Trafos hinzufügen.

## 12. `BackendCapabilities`

```cpp
struct BackendCapabilities final {
    std::string backendId;
    std::size_t maxIdentifierLength = 63;
    bool supportsMultipleGeometryColumns = true;
    bool supportsNativeUuid = true;
    bool supportsArrays = false;
    bool supportsJson = false;
    bool supportsCurvedGeometry = false;
    bool curvedGeometryRequiresExtensionRegistration = false;
};
```

Factory:

```cpp
BackendCapabilities postgresCapabilities();       // supportsCurvedGeometry = true
BackendCapabilities geoPackageCapabilities();     // supportsCurvedGeometry = true, extension registration required
```

Zusätzliche Mapping-Value-Types:

```cpp
enum class NameQualification {
    Optimized,
    TopicQualified,
    FullyQualified
};

struct NamingOptions final {
    NameQualification qualification = NameQualification::Optimized;
    std::optional<std::size_t> maxIdentifierLength;
    bool lowerCase = true;
};

struct CrsBinding final {
    std::string authority = "EPSG";
    int code = 0;
    std::optional<model::DomainId> genericDomain;
};

enum class StorageGeometryKind {
    Point,
    MultiPoint,
    LineString,
    MultiLineString,
    Polygon,
    MultiPolygon
};

struct DecimalSpec final {
    std::uint32_t precision;
    std::uint32_t scale;
};

struct GeometryColumnSpec final {
    StorageGeometryKind kind;
    int dimension;
    CrsBinding crs;
};
```

## 13. Mapping IDs

```cpp
struct TableId final { std::string value; };
struct ColumnId final { std::string value; };
struct PropertyMappingId final { std::string value; };
```

Diese IDs sind fachlich stabil und getrennt von SQL-Namen.

## 14. Property Path

```cpp
enum class PathSegmentKind {
    Property,
    Element,
    TypeDiscriminator
};

struct PropertyPathSegment final {
    PathSegmentKind kind;
    model::PropertyId property;
    std::optional<std::uint32_t> index;
};

struct PropertyPath final {
    std::vector<PropertyPathSegment> segments;
    std::string canonicalKey() const;
};
```

## 15. Spaltentypen

```cpp
enum class LogicalColumnKind {
    Boolean,
    Int32,
    Int64,
    Decimal,
    Double,
    String,
    Uuid,
    Date,
    Time,
    Timestamp,
    Binary,
    Xml,
    Geometry
};
```

## 16. Column Source

```cpp
enum class SystemColumnKind {
    InternalId,
    IliTid,
    TypeDiscriminator,
    BasketId,
    DatasetName,
    Sequence,
    ParentId,
    ParentAttribute,
    ParentType,
    ReferenceOrder
};

struct SystemColumnSource final { SystemColumnKind kind; };
struct PropertyColumnSource final { PropertyPath path; };
struct ReferenceColumnSource final { model::PropertyId property; };
struct GeometryColumnSource final { model::PropertyId property; };

using ColumnSource = std::variant<
    SystemColumnSource,
    PropertyColumnSource,
    ReferenceColumnSource,
    GeometryColumnSource>;
```

## 17. `ColumnMapping`

```cpp
struct ColumnMapping final {
    ColumnId id;
    std::string sqlName;
    LogicalColumnKind logicalKind;
    ColumnSource source;
    bool nullable = true;
    bool primaryKey = false;
    std::optional<std::uint32_t> maxLength;
    std::optional<DecimalSpec> decimal;
    std::optional<GeometryColumnSpec> geometry;
};
```

## 18. Table Kind

```cpp
enum class TableKind {
    Object,
    Association,
    Structure,
    PrimitiveCollection,
    SecondaryGeometry,
    Metadata
};
```

## 19. Relationale Hilfsmappings

```cpp
struct ForeignKeyMapping final {
    std::string stableName;
    TableId sourceTable;
    std::vector<ColumnId> sourceColumns;
    TableId targetTable;
    std::vector<ColumnId> targetColumns;
};

struct IndexMapping final {
    std::string stableName;
    TableId table;
    std::vector<ColumnId> columns;
    bool unique = false;
    bool spatial = false;
};

struct ParentLinkMapping final {
    TableId parentTable;
    model::PropertyId ownerProperty;
    ColumnId parentIdColumn;
    std::optional<ColumnId> parentAttributeColumn;
    std::optional<ColumnId> parentTypeColumn;
    std::optional<ColumnId> sequenceColumn;
};

struct OidMapping final {
    ColumnId column;
    std::optional<model::DomainId> domain;
    bool uuid = false;
};

struct MetadataPlan final {
    std::string profile;
    std::vector<std::pair<std::string, std::string>> settings;
};
```

Die konkrete Metadata-Plan-Implementierung wird später um typisierte Class-/Attribute-/Table-/Column-Records ergänzt; `pair` ist nur die vereinfachte Settings-Darstellung in dieser Signaturskizze.

## 20. `TableMapping`

```cpp
struct TableMapping final {
    TableId id;
    std::string sqlName;
    TableKind kind;
    std::vector<ColumnMapping> columns;
    std::vector<ForeignKeyMapping> foreignKeys;
    std::vector<IndexMapping> indexes;
    std::optional<model::ClassId> mappedClass;
    std::optional<TableId> mainTable;
};
```

Helper methods MAY:

```cpp
const ColumnMapping& column(ColumnId) const;
std::optional<ColumnId> systemColumn(SystemColumnKind) const;
```

## 21. Vererbung

```cpp
enum class ClassStorageStrategy {
    Superclass,
    Subclass,
    NewClass,
    NewAndSubclass
};

struct InheritanceMapping final {
    model::ClassId classId;
    ClassStorageStrategy strategy;
    std::optional<model::ClassId> baseClass;
    std::vector<TableId> tableChain;
    std::optional<std::string> discriminatorValue;
};
```

## 22. `ClassMapping`

```cpp
struct ClassMapping final {
    model::ClassId classId;
    TableId mainTable;
    InheritanceMapping inheritance;
    std::optional<OidMapping> oid;
    std::vector<PropertyMappingId> properties;
    bool topLevelTransferable = true;
};
```

## 23. Property Mappings

### Scalar

```cpp
struct ScalarMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    PropertyPath path;
    TableId table;
    ColumnId column;
    model::ScalarKind scalarKind;
};
```

### Collection

```cpp
struct CollectionMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    TableId table;
    ColumnId rowIdColumn;
    ColumnId parentIdColumn;
    ColumnId valueColumn;
    std::optional<ColumnId> sequenceColumn;
    bool ordered;
};
```

### Structure

```cpp
struct StructureMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    model::ClassId structureClass;
    TableId table;
    ParentLinkMapping parent;
    bool ordered;
};
```

### Reference

```cpp
enum class ReferenceStorage {
    InternalSqlId,
    ExternalIliTid
};

struct ReferenceTarget final {
    model::ClassId classId;
    TableId table;
};

struct ReferenceMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    TableId sourceTable;
    ColumnId valueColumn;
    ReferenceStorage storage;
    std::vector<ReferenceTarget> targets;
    bool external;
    std::optional<ColumnId> orderColumn;
};
```

### Geometry

```cpp
struct GeometryMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    TableId table;
    ColumnId column;
    model::GeometryKind interlisKind;
    StorageGeometryKind storageKind;
    int dimension;
    CrsBinding crs;
    ArcStorage arcStorage = ArcStorage::PreserveCurves;
    std::optional<double> arcTolerance;
};
```

### Variant

```cpp
using PropertyMapping = std::variant<
    ScalarMapping,
    CollectionMapping,
    StructureMapping,
    ReferenceMapping,
    GeometryMapping>;
```

## 24. `RelationalModel`

```cpp
class RelationalModel final {
public:
    const std::string& profile() const noexcept;
    const BackendCapabilities& capabilities() const noexcept;

    const std::vector<TableMapping>& tables() const noexcept;
    const std::vector<ClassMapping>& classes() const noexcept;
    const std::vector<PropertyMapping>& properties() const noexcept;

    const TableMapping& table(TableId) const;
    const ClassMapping& classMapping(model::ClassId) const;
    const PropertyMapping& propertyMapping(PropertyMappingId) const;

    const MetadataPlan& metadataPlan() const noexcept;
    std::string canonicalJson() const;
    std::string fingerprint() const;
};
```

Construction nur durch Builder/Planner; keine öffentlichen mutierenden Methoden.

## 25. Naming

```cpp
class NamingPolicy final {
public:
    explicit NamingPolicy(NamingOptions, BackendCapabilities);

    std::string preferredTableName(const model::ClassInfo&) const;
    std::string preferredSecondaryTableName(
        const model::ClassInfo&,
        const model::PropertyInfo&,
        TableKind) const;
    std::string preferredColumnName(
        const PropertyPath&) const;
};
```

```cpp
class NameRegistry final {
public:
    std::string allocateTable(std::string preferred,
                              std::string stableSourceKey);
    std::string allocateColumn(TableId,
                               std::string preferred,
                               std::string stableSourceKey);
    bool containsTable(std::string_view) const;
};
```

## 26. `MappingPlanner`

```cpp
class MappingPlanner final {
public:
    MappingPlanner(const model::ModelView&,
                   MappingOptions,
                   BackendCapabilities);

    RelationalModel plan() const;
};
```

`plan()` intern:

```text
collect transfer classes
validate profile preconditions
plan inheritance
allocate class tables
plan scalar properties
plan structures/collections
plan references/associations
plan geometries
plan metadata
validate invariants
freeze result
```

## 27. `MappingValidator`

```cpp
class MappingValidator final {
public:
    void validate(const RelationalModel&) const;
};
```

Fehler → `MappingInvariantViolation`.

## 28. `MappingCatalog`

Runtime-/persistierte Sicht:

```cpp
class MappingCatalog final {
public:
    static MappingCatalog fromRelationalModel(const RelationalModel&);

    const ClassMapping& classByIliName(std::string_view fqn) const;
    const ClassMapping& classById(model::ClassId) const;
    const TableMapping& table(TableId) const;
    const std::vector<PropertyMapping>& properties(model::ClassId) const;

    std::string profile() const;
    std::string fingerprint() const;
};
```

---

# D. Schema

Namespace: `ili2db::schema`

## 29. `DataType`

```cpp
struct DecimalType { std::uint32_t precision; std::uint32_t scale; };
struct VarcharType { std::uint32_t length; };
struct GeometryType {
    GeometryKind kind;
    int dimension;
    int srid;
};

using DataType = std::variant<
    BooleanType,
    Int32Type,
    Int64Type,
    DecimalType,
    DoubleType,
    VarcharType,
    TextType,
    UuidType,
    DateType,
    TimeType,
    TimestampType,
    BinaryType,
    XmlType,
    JsonType,
    GeometryType>;
```

## 30. Schema Objects

```cpp
struct Column final {
    std::string name;
    DataType type;
    bool nullable;
    std::optional<std::string> defaultExpression;
};

struct ForeignKey final {
    std::string name;
    std::vector<std::string> columns;
    std::string referencedTable;
    std::vector<std::string> referencedColumns;
};

struct Index final {
    std::string name;
    std::vector<std::string> columns;
    bool unique = false;
    IndexKind kind = IndexKind::Btree;
};
```

## 31. `SchemaLowerer`

```cpp
class SchemaLowerer final {
public:
    Schema lower(const mapping::RelationalModel&) const;
};
```

Constructor darf Backend type policy erhalten, aber kein DB-Connection-Objekt.

## 32. `SqlDialect`

```cpp
class SqlDialect {
public:
    virtual ~SqlDialect() = default;
    virtual std::vector<SqlStatement> renderCreate(
        const Schema&) const = 0;
    virtual std::string renderInsert(
        const mapping::TableMapping&) const = 0;
    virtual std::string renderDeferredReferenceUpdate(
        const mapping::ReferenceMapping&) const = 0;
};
```

---

# E. DB Abstraction

Namespace: `ili2db::db`

## 33. `DbValue`

```cpp
struct Null final {};

using DbValue = std::variant<
    Null,
    bool,
    std::int32_t,
    std::int64_t,
    double,
    DecimalValue,
    std::string,
    Uuid,
    Bytes,
    DateValue,
    TimeValue,
    TimestampValue,
    GeometryDbValue>;
```

## 34. Transaction

```cpp
class Transaction {
public:
    virtual ~Transaction() = default;
    virtual void commit() = 0;
    virtual void rollback() = 0;
};
```

Destructor MUST rollback durchführen, wenn weder commit noch rollback explizit erfolgte.

## 35. Prepared Statement

```cpp
class PreparedStatement {
public:
    virtual ~PreparedStatement() = default;
    virtual void execute(const std::vector<DbValue>& params) = 0;
    virtual void addBatch(const std::vector<DbValue>& params);
    virtual void flushBatch();
};
```

Batch methods dürfen Default-Fallback auf Einzelexecute haben.

## 36. Row Cursor

```cpp
class RowCursor {
public:
    virtual ~RowCursor() = default;
    virtual bool next() = 0;
    virtual bool isNull(std::size_t) const = 0;
    virtual DbValue value(std::size_t) const = 0;
};
```

## 37. Connection

Wie in Dokument 02 definiert. Zusätzlich:

```cpp
virtual bool tableExists(std::string_view schema,
                         std::string_view table) = 0;
```

Nur wenn dies wirklich backendneutral sinnvoll bleibt; sonst in Inspector verschieben.

---

# F. Metadata

Namespace: `ili2db::metadata`

## 38. Records

```cpp
struct ModelRecord final {
    std::string modelName;
    std::string iliVersion;
    std::optional<std::string> fileContent;
};

struct ClassNameRecord final {
    std::string iliName;
    std::string sqlName;
};

struct AttributeNameRecord final {
    std::string iliName;
    std::string ownerSqlTable;
    std::string sqlName;
};

struct SettingRecord final {
    std::string key;
    std::string value;
};
```

Analog für inheritance/table/column properties, dataset, basket.

## 39. Metadata-Dialekt

```cpp
enum class MetadataDialect {
    PostgreSql,
    GeoPackage
};

struct StoredModelSource final {
    std::string uri;
    std::string modelName;
    std::string content;
};

struct DatasetRecord final {
    std::int64_t sqlId;
    std::string name;
};

struct BasketRecord final {
    std::int64_t sqlId;
    std::string basketId;
    std::string topic;
    std::int64_t datasetSqlId;
};
```

## 40. `MetadataRepository`

```cpp
class MetadataRepository final {
public:
    explicit MetadataRepository(MetadataDialect dialect);

    void createMetadataSchema(db::Connection&,
                              const mapping::MetadataPlan&) const;

    void writeMapping(db::Connection&,
                      const mapping::MappingCatalog&,
                      const ModelSourceBundle&) const;

    mapping::MappingCatalog readMapping(
        db::Connection&,
        const model::ModelView&) const;

    std::vector<StoredModelSource> readModels(db::Connection&) const;

    DatasetRecord ensureDataset(db::Connection&,
                                std::string_view name) const;

    BasketRecord createBasket(db::Connection&,
                              const DatasetRecord&,
                              const iox::StartBasketEvent&) const;
};
```

Die Repository-Klasse darf intern auf kleinere Table Gateways delegieren.

---

# G. Transfer

Namespace: `ili2db::transfer`

## 41. Transfer-Value-Types

```cpp
struct ObjectIdentity final {
    std::int64_t sqlId;
    std::optional<std::string> iliTid;
    model::ClassId concreteClass;
    std::int64_t basketSqlId;
};

struct ImportContext final {
    std::int64_t datasetSqlId;
    std::int64_t basketSqlId;
    std::string basketId;
    std::string topic;
};

struct GeometryValue final {
    Bytes wkb;
    int srid;
    int dimension;
};

struct RowMutation final {
    mapping::TableId table;
    std::vector<std::pair<mapping::ColumnId, db::DbValue>> values;
};

struct TransferIdentity final {
    std::string iliTid;
    model::ClassId classId;
};

struct ObjectRecord final {
    std::int64_t sqlId;
    model::ClassId classId;
    std::vector<db::DbValue> values;
};

struct ImportOptions final {
    std::optional<std::string> datasetName;
    bool importTransferIds = true;
};

struct ExportOptions final {
    std::optional<std::string> datasetName;
    iox::XtfVersion xtfVersion = iox::XtfVersion::V23;
};

struct ImportReport final {
    std::uint64_t baskets = 0;
    std::uint64_t objects = 0;
    std::uint64_t structureRows = 0;
    std::uint64_t collectionRows = 0;
    std::uint64_t associationRows = 0;
    std::uint64_t deferredReferences = 0;
};

struct ExportReport final {
    std::uint64_t baskets = 0;
    std::uint64_t objects = 0;
};
```

`GeometryDbValue` in `db::DbValue` ist die DB-seitige Entsprechung mit WKB/Bytes plus SRID und wird in der DB-Schicht definiert.

## 42. `ValueCodec`

Siehe Dokument 04. Zusätzlich:

```cpp
std::optional<db::DbValue> decodeOptionalPrimitive(...);
```

Nullability wird nicht durch leeren String dargestellt.

## 43. `IdentityKey`

```cpp
struct IdentityKey final {
    std::optional<std::string> basketId;
    std::string iliTid;
};
```

Hash/equality explizit implementieren.

## 44. `IdentityMap`

```cpp
class IdentityMap final {
public:
    bool add(IdentityKey, ObjectIdentity);
    std::optional<ObjectIdentity> find(const IdentityKey&) const;
    std::size_t size() const noexcept;
};
```

Duplicate TID → Fehler, ausser Mapping-/Transferregel erlaubt den Scope explizit.

## 45. Deferred References

```cpp
struct DeferredReference final {
    mapping::TableId table;
    mapping::ColumnId column;
    std::int64_t sourceSqlId;
    IdentityKey target;
    mapping::PropertyMappingId referenceMapping;
};

class ReferenceUpdater {
public:
    virtual ~ReferenceUpdater() = default;
    virtual void update(const DeferredReference&,
                        const ObjectIdentity& target) = 0;
};
```

## 46. `DeferredReferenceQueue`

```cpp
class DeferredReferenceQueue final {
public:
    void add(DeferredReference);
    std::size_t resolveAvailable(
        const IdentityMap&,
        ReferenceUpdater&);
    void resolveAllOrThrow(
        const IdentityMap&,
        ReferenceUpdater&);
    std::size_t size() const noexcept;
};
```

## 47. `StatementCache`

```cpp
class StatementCache final {
public:
    StatementCache(db::Connection&,
                   const schema::SqlDialect&,
                   const mapping::MappingCatalog&);

    db::PreparedStatement& insert(mapping::TableId);
    db::PreparedStatement& deferredReferenceUpdate(
        mapping::PropertyMappingId);
    void flush();
};
```

## 48. `ObjectRowEncoder`

```cpp
class ObjectRowEncoder final {
public:
    ObjectRowEncoder(const mapping::MappingCatalog&,
                     const ValueCodec&,
                     GeometryBridge&);

    std::vector<RowMutation> encodeTopLevel(
        const iox::IomObject&,
        const ObjectIdentity&,
        const ImportContext&) const;
};
```

Wenn Streaming ohne grosses Vector besser ist, darf Callback/Sink verwendet werden:

```cpp
void encodeTopLevel(..., RowMutationSink&) const;
```

Diese Variante ist langfristig vorzuziehen.

## 49. `GeometryBridge`

```cpp
class GeometryBridge final {
public:
    GeometryValue toDatabaseGeometry(
        const iox::IomObject&,
        const mapping::GeometryMapping&) const;

    iox::IomObject toIomGeometry(
        const db::GeometryDbValue&,
        const mapping::GeometryMapping&) const;
};
```

Intern:

- iox IOM→WKB.
- lokaler WKB→IOM.
- kein DB-spezifischer GPKG-Header; der liegt im gpkg backend binder.

## 50. `EventImporter`

```cpp
class EventImporter final {
public:
    EventImporter(ImportSession&);
    void accept(const iox::IoxEvent&);
};
```

Die Session kontrolliert State; EventImporter darf ein dünner Dispatcher sein.

## 51. `ImportSession`

Detaillierte Methoden wie Dokument 04. Ergänzend:

```cpp
ImportReport run(iox::Reader& reader);
```

`run` SHOULD die bevorzugte High-Level-Methode sein; einzelne Eventmethoden bleiben testbar intern/public-internal.

## 52. Export read plan

```cpp
class ClassReadPlanBuilder final {
public:
    ClassReadPlan build(
        const mapping::ClassMapping&,
        const mapping::MappingCatalog&,
        const schema::SqlDialect&) const;
};
```

## 53. `ExportLookup`

```cpp
class ExportLookup final {
public:
    ExportLookup(db::Connection&,
                 const mapping::MappingCatalog&);

    TransferIdentity targetIdentity(
        std::int64_t sqlId,
        const mapping::ReferenceMapping&);

    std::vector<ObjectRecord> structures(
        const ObjectRecord& parent,
        const mapping::StructureMapping&);
};
```

## 54. `ObjectAssembler`

Wie Dokument 04. MUST Property-Mapping-Visitor verwenden, nicht switch auf SQL-Spaltennamen.

## 55. `ExportSession`

```cpp
class ExportSession final {
public:
    ExportSession(db::Connection&,
                  const model::ModelView&,
                  mapping::MappingCatalog,
                  ExportOptions);

    ExportReport run(iox::Writer& writer);
};
```

---

# H. PostgreSQL

Namespace: `ili2db::postgres`

## 56. `PgConnection`

```cpp
class PgConnection final : public db::Connection {
public:
    static PgConnection connect(const PgConnectionOptions&);
    ~PgConnection() override;
    ...
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
```

libpq-Typen nicht in öffentlichen Core-Headern exponieren.

## 57. `PostgresDialect`

```cpp
class PostgresDialect final : public schema::SqlDialect {
public:
    std::vector<schema::SqlStatement> renderCreate(...) const override;
    std::string quoteIdentifier(std::string_view) const override;
    std::string placeholder(std::size_t) const override;
    std::string renderInsert(...) const override;
    std::string renderDeferredReferenceUpdate(...) const override;
};
```

## 58. `PostgisGeometryBinder`

```cpp
class PostgisGeometryBinder final {
public:
    db::DbValue bind(const GeometryValue&) const;
    std::string insertExpression(std::size_t parameterIndex,
                                 int srid) const;
    GeometryDbValue decode(const db::DbValue&) const;
};
```

Implementation darf Binder und SQL expression builder zusammenlegen, aber Geometry-spezifische PostGIS-Semantik nicht in `ObjectRowEncoder` mischen.

## 59. `PgSchemaInspector`

```cpp
class PgSchemaInspector final {
public:
    IntrospectedSchema inspect(db::Connection&,
                               std::string_view schema) const;
};
```

---

# I. GeoPackage

Namespace: `ili2db::gpkg`

## 60. `SqliteConnection`

```cpp
class SqliteConnection final : public db::Connection {
public:
    static SqliteConnection open(const SqliteOptions&);
    ~SqliteConnection() override;
    ...
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
```

SQLite-Details bleiben im Backend.

## 61. `GeoPackageInitializer`

```cpp
class GeoPackageInitializer final {
public:
    void initialize(SqliteConnection&,
                    const GeoPackageOptions&) const;
    void verifyExisting(SqliteConnection&) const;
};
```

## 62. `GeoPackageDialect`

Implementiert `SqlDialect` für SQLite/GPKG.

Zusätzliche Methoden MAY:

```cpp
std::vector<SqlStatement> geometryMetadataStatements(
    const schema::Schema&) const;
```

## 63. `GeoPackageGeometryCodec`

Wie Dokument 05.

Zusätzliche interne Methoden:

```cpp
Header parseHeader(ByteView) const;
Bytes writeHeader(const Header&) const;
```

## 64. `GeoPackageCatalogWriter`

```cpp
class GeoPackageCatalogWriter final {
public:
    void registerTable(SqliteConnection&,
                       const schema::Table&) const;
    void registerGeometry(SqliteConnection&,
                          const schema::Table&,
                          const schema::Column&) const;
    void ensureSrs(SqliteConnection&, int epsg) const;
};
```

## 65. `GeoPackageSchemaInspector`

Liest sowohl SQLite-Schema als auch `gpkg_*`-Metadaten.

---

# J. High-Level Engine und CLI

Namespace: `ili2db`

## 66. High-Level Value Types

```cpp
struct ModelSourceBundle final {
    std::vector<ilic::ModelSource> sources;
    std::vector<std::string> roots;
};

using BackendTarget = std::variant<
    postgres::PgConnectionOptions,
    gpkg::SqliteOptions>;
```

`ModelInspection` ist ein read-only DTO für `inspect-model`; sein kanonisches JSON ist Test-/CLI-Vertrag, nicht zwingend eine langfristige binäre ABI.

## 67. Request-Typen

```cpp
struct CreateSchemaRequest final {
    ModelSourceBundle models;
    BackendTarget target;
    mapping::MappingOptions mapping;
};

struct ImportRequest final {
    ModelSourceBundle models;
    BackendTarget target;
    std::filesystem::path xtf;
    ImportOptions options;
};

struct ExportRequest final {
    BackendTarget source;
    std::filesystem::path xtf;
    ExportOptions options;
};
```

`ExportRequest` braucht ModelSources nur als Override/Fallback, weil die DB-Modellmetadaten primäre Quelle sind.

## 68. `Engine`

```cpp
class Engine final {
public:
    void createSchema(const CreateSchemaRequest&);
    ImportReport importXtf(const ImportRequest&);
    ExportReport exportXtf(const ExportRequest&);

    model::ModelInspection inspectModel(const ModelSourceBundle&) const;
    mapping::RelationalModel inspectMapping(
        const ModelSourceBundle&,
        const mapping::MappingOptions&,
        const mapping::BackendCapabilities&) const;
};
```

`Engine` ist Orchestrator, enthält keine fachliche Mappinglogik.

## 69. CLI Controller

```cpp
class CliApplication final {
public:
    int run(int argc, char** argv);
};
```

Subcommands delegieren an Engine/Inspector. Parser-Bibliothek MAY verwendet werden, solange sie klein und C++17-kompatibel ist.

---

# K. API-Stabilität

## 70. Ab Phase 6 als stabil zu behandeln

- `MappingOptions` Profile-Felder.
- `Engine` High-Level-Operationen.
- `ImportReport` / `ExportReport`.
- `BackendTarget`.
- CMake Targets.

Intern dürfen `MappingPlanner`-Pässe und DB-Implementierungsdetails weiterhin refaktoriert werden.

## 71. Was nicht Public API werden soll

MUST NOT vorschnell exportiert werden:

- raw `metamodel::*` Pointer.
- libpq `PGconn*`.
- sqlite `sqlite3*`.
- interne Java-kompatible Metadata-Tagkonstanten als allgemeine Fach-API.
- Planner-Mutatoren.
