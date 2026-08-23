# 04 – Transfer: Import und Export

## 1. Grundsatz

Import und Export sind zwei Richtungen desselben Mappings.

MUST:

```text
             MappingCatalog
              /         \
             /           \
        Import           Export
     IOM → rows        rows → IOM
```

Keiner der beiden Pfade darf eine eigene Objekt→Tabellen-Abbildung erfinden.

## 2. Eventmodell

`iox-cpp` liefert bzw. konsumiert Events wie Transferstart, Basketstart, Object und Basket-/Transferende.

`EventImporter` verarbeitet diese Ereignisse als Zustandsmaschine.

Vorgeschlagener Zustand:

```cpp
enum class ImportState {
    BeforeTransfer,
    InTransfer,
    InBasket,
    Finished,
    Failed
};
```

Ungültige Eventreihenfolgen führen zu `TransferError`.

## 3. `ImportSession`

Verantwortung:

- DB-Transaction verwalten.
- MappingCatalog halten.
- Dataset/Basket-Kontext verwalten.
- `IdentityMap` und `DeferredReferenceQueue` besitzen.
- `StatementCache` besitzen.
- Statistiken sammeln.

Nicht verantwortlich:

- Property-Typen aus dem Metamodell neu ableiten.
- SQL-Spaltennamen berechnen.

Vorgesehene API:

```cpp
class ImportSession final {
public:
    ImportSession(db::Connection&,
                  const mapping::MappingCatalog&,
                  ImportOptions);

    void startTransfer(const iox::StartTransferEvent&);
    void startBasket(const iox::StartBasketEvent&);
    void importObject(const iox::ObjectEvent&);
    void endBasket(const iox::EndBasketEvent&);
    ImportReport finishTransfer(const iox::EndTransferEvent&);
    void rollback();
};
```

## 4. Transaction-Semantik

MVP:

- ein XTF-Import läuft in einer DB-Transaction.
- Erfolg → Commit am Transferende.
- Fehler → Rollback.

Später MAY Basket-weise Commit unterstützt werden; das ist nicht MVP, weil es Fehler- und Referenzsemantik verändert.

## 5. Dataset und Basket

### 5.1 Dataset

Beim Import wird ein Dataset bestimmt:

- explizit via `ImportOptions.datasetName`, oder
- deterministisch/automatisch generiert, wenn Profile dies erlaubt.

`T_ILI2DB_DATASET` enthält mindestens interne ID und Datasetname.

### 5.2 Basket

Bei `StartBasketEvent`:

1. Topic bestimmen und gegen MappingCatalog prüfen.
2. Basket-ID/BID übernehmen oder erzeugen gemäss Optionen.
3. Zeile in `T_ILI2DB_BASKET` sicherstellen.
4. `currentBasketSqlId` setzen.

Alle Top-Level-Objekte dieses Baskets erhalten `T_basket`.

### 5.3 Basket Domains

INTERLIS-2.4-Domainbindings werden im Basismodell berücksichtigt. Komplexe deferred generic Bindings sind ein späterer Ausbau. Unbekannte Bindings dürfen nicht ignoriert werden.

## 6. Objektimport

Ablauf für jedes Objekt:

```text
ObjectEvent
   ↓
ClassId über MappingCatalog
   ↓
ObjectIdentity bestimmen
   ↓
ClassMapping + tableChain
   ↓
ObjectRowEncoder
   ↓
0..n RowMutation
   ↓
Prepared Statements
   ↓
IdentityMap aktualisieren
   ↓
Deferred refs soweit möglich auflösen
```

## 7. `ObjectIdentity`

```cpp
struct ObjectIdentity final {
    std::int64_t sqlId;
    std::optional<std::string> iliTid;
    model::ClassId concreteClass;
    std::int64_t basketSqlId;
};
```

`sqlId` wird einmal pro INTERLIS-Objekt vergeben und für alle Zeilen seiner Vererbungskette verwendet.

## 8. ID-Generator

Interface:

```cpp
class IdGenerator {
public:
    virtual ~IdGenerator() = default;
    virtual std::int64_t nextId() = 0;
};
```

Backendimplementierungen:

- PostgreSQL: Sequenz oder optimierter Block-/HiLo-Generator später.
- GeoPackage: DB-seitige oder pro Transaction sichere Integer-ID-Erzeugung.

MVP SHOULD einfach und korrekt sein. Performanceoptimierung folgt nach Profiling.

## 9. `ObjectRowEncoder`

Input:

- IOM object,
- `ObjectIdentity`,
- `ClassMapping`,
- MappingCatalog,
- Basket-Kontext.

Output:

```cpp
struct RowMutation final {
    mapping::TableId table;
    MutationKind kind; // MVP nur Insert
    std::vector<BoundColumnValue> values;
};
```

MUST:

- Root→Leaf-Tabellenreihenfolge bei Vererbung einhalten, sofern FKs das verlangen.
- `T_Type` aus `ClassMapping`, nicht aus ungeprüftem XTF-Tagstring ableiten.
- `T_Ili_Tid` gemäss `OidMapping` binden.
- Properties in Mapping-Reihenfolge schreiben.

## 10. Primitive Property-Werte

`ValueCodec` konvertiert zwischen IOM-Lexemen und `DbValue`.

```cpp
class ValueCodec final {
public:
    db::DbValue decodePrimitive(
        std::string_view lexical,
        const mapping::ScalarMapping&) const;

    std::string encodePrimitive(
        const db::DbValue&,
        const mapping::ScalarMapping&) const;
};
```

MUST:

- Boolean strikt behandeln.
- Integer mit Overflow-Prüfung.
- Decimal ohne unbeabsichtigten Precision-Verlust.
- UUID lokal normalisieren/validieren.
- Datum/Zeit deterministisch parsen/formatieren.

Keine Abhängigkeit zu ilivalidator.

## 11. Structures

Beim Import einer Structure-Property:

- Parent-Objekt bleibt Hauptobjekt.
- jede Structure-Instanz wird durch `StructureRowEncoder` in Structure-Table-Zeilen übersetzt.
- Parent-Link und Property-Identität werden geschrieben.
- LIST-Position wird geschrieben.
- verschachtelte Structures werden rekursiv als weitere Rows geplant.

MUST:

- Rekursion gegen pathologische Zyklen im Modell absichern.
- Daten nicht über unbeschränkte Queue im RAM sammeln. Structure-Subtree darf unmittelbar geschrieben werden, wenn Referenzen dies zulassen.

## 12. Primitive Collections

`CollectionRowEncoder` erzeugt pro Wert eine Secondary-Table-Zeile.

```cpp
class CollectionRowEncoder final {
public:
    std::vector<RowMutation> encode(
        const iox::IomObject& owner,
        const mapping::CollectionMapping&,
        const ObjectIdentity&) const;
};
```

LIST:

- `sequence = 0..n-1` oder 1..n gemäss festgelegtem Profile; Wahl muss Java-Oracle entsprechen und in Tests fixiert sein.

BAG:

- keine fachliche Sortierung versprechen.

## 13. Referenzen

### 13.1 `IdentityMap`

```cpp
class IdentityMap final {
public:
    void add(std::string iliTid, ObjectIdentity identity);
    std::optional<ObjectIdentity> find(std::string_view iliTid) const;
};
```

Scope des Keys muss Basket-/Topic-Regeln berücksichtigen, falls TID nicht transferweit eindeutig ist. Das konkrete Key-Objekt SHOULD daher Basketkontext einschliessen statt nur String zu verwenden.

### 13.2 Deferred References

```cpp
struct DeferredReference final {
    mapping::TableId table;
    mapping::ColumnId column;
    std::int64_t sourceSqlId;
    ReferenceKey target;
    mapping::ReferenceMapping mapping;
};
```

`DeferredReferenceQueue::resolveAvailable()` wird nach neuen Identities aufgerufen. `resolveAllOrThrow()` spätestens vor Commit.

Externe Referenzen werden nicht als ungelöste interne Referenz behandelt.

## 14. Associations

### 14.1 Normale Association-Objekte

Wenn XTF ein Association-Objekt liefert:

- `ClassMapping` vom Association-Typ auflösen.
- eigene `T_Id` vergeben.
- Rollen als Referenzen binden.
- Association-Attribute normal binden.

### 14.2 Embedded Link mit eigener DB-Tabelle

Wenn eine Association transferseitig embedded ist, aber wegen eigener Attribute relational eine Tabelle besitzt:

- `EventImporter` erkennt den embedded Link aus dem owner object.
- `AssociationRowEncoder` erzeugt daraus eine Association-Zeile.
- Source-/Target-Rollen werden explizit gesetzt.

Dieses Verhalten bekommt eigene isolierte Tests; es darf nicht als Sonderfall in generischen Reference-Code versteckt werden.

## 15. Geometrieimport

`GeometryBridge` verwendet IOM→WKB aus `iox-cpp`, soweit die bestehende API dies unterstützt.

```cpp
struct GeometryValue final {
    std::vector<std::uint8_t> wkb;
    int srid;
    int dimension;
};
```

Backend-Binding:

- PostgreSQL: lineare oder SQL/MM-erweiterte WKB/EWKB-Geometrie + SRID an PostGIS binden. INTERLIS-Kreisbögen werden im MVP **nativ** als `CIRCULARSTRING`/`COMPOUNDCURVE`, Flächen mit Bögen als `CURVEPOLYGON` und Multi-Geometrien als `MULTICURVE`/`MULTISURFACE` gespeichert.
- GeoPackage: `GeoPackageGeometryCodec::encode()` erzeugt GeoPackageBinary. Nicht-lineare Typen werden über die standardisierte GeoPackage Non-Linear Geometry Types Extension gespeichert und in `gpkg_extensions` registriert.

Die kanonische interne Geometry-Repräsentation MUST Kreisbögen verlustfrei erhalten. **Arc-Stroking ist keine MVP-Voraussetzung und kein Default.** Eine spätere/explizite `Stroke`-Option ist ein Kompatibilitäts-Outputprofil für Clients, die keine Kurven unterstützen; erst dann gilt eine Toleranz als Mappingparameter.

## 16. Prepared Statements

`StatementCache` baut Statements aus dem MappingCatalog einmal pro Table/MutationKind.

MUST:

- Parameterreihenfolge aus `TableMapping.columns`, nicht aus Hashmap-Reihenfolge.
- SQL-Text wird vom Backend erstellt.
- keine Stringkonkatenation von Nutzwerten.

## 17. Importreport

```cpp
struct ImportReport final {
    std::uint64_t baskets;
    std::uint64_t objects;
    std::uint64_t structureRows;
    std::uint64_t collectionRows;
    std::uint64_t associationRows;
    std::uint64_t deferredReferences;
    std::chrono::milliseconds duration;
};
```

Statistiken sind Diagnosemittel, nicht Mappinglogik.

---

# Export

## 18. `ExportSession`

Verantwortung:

- MappingCatalog aus DB laden.
- Modellquellen laden/kompilieren.
- Dataset/Baskets auswählen.
- pro Basket Objekte in stabiler Reihenfolge streamen.
- SQL-IDs in TIDs zurückübersetzen.
- IOM-Objekte assemblieren.
- Events an `IlicXtfWriter` senden.

API:

```cpp
class ExportSession final {
public:
    ExportSession(db::Connection&,
                  mapping::MappingCatalog,
                  ExportOptions);

    ExportReport writeTo(iox::Writer& writer);
};
```

## 19. Export Query Plan

Für jede `ClassMapping` wird ein `ClassReadPlan` erzeugt.

```cpp
struct ClassReadPlan final {
    model::ClassId classId;
    std::vector<mapping::TableId> tableChain;
    std::string sql;
    std::vector<ResultColumnBinding> bindings;
};
```

Bei Vererbung:

- Tabellen über `T_Id` verbinden.
- erforderliche Joins deterministisch erzeugen.
- `T_Type` verwenden, um konkrete Klassen zu unterscheiden.

MUST:

- keine `SELECT *`.
- ResultColumnBindings explizit definieren.

## 20. Reihenfolge der exportierten Objekte

INTERLIS verlangt nicht generell eine fachliche Objektordnung, aber deterministische Tests sind wichtig.

MVP SHOULD:

- Baskets deterministisch wählen.
- Top-Level-Objekte nach `T_Id` sortieren.
- LIST-Structures/Collections nach `T_Seq` sortieren.

Diese Ordnung ist Implementierungsdeterminismus, keine fachliche Zusatzsemantik.

## 21. `ObjectAssembler`

```cpp
class ObjectAssembler final {
public:
    iox::IomObject assemble(
        const ObjectRecord&,
        const mapping::ClassMapping&,
        ExportLookup&) const;
};
```

Aufgaben:

- Tag aus Ili-Klasse bilden.
- OID/TID setzen.
- primitive Properties setzen.
- Referenzobjekte setzen.
- Structures rekursiv laden.
- Collections in richtiger Reihenfolge setzen.
- Geometrien dekodieren.

## 22. Referenzexport

Interne DB-Referenz enthält SQL-ID. XTF braucht TID/OID.

`ExportLookup` bietet:

```cpp
std::optional<TransferIdentity> lookupTarget(
    std::int64_t sqlId,
    const mapping::ReferenceMapping&);
```

Optimierung:

- kleiner LRU/Hash-Cache zulässig.
- kein vollständiges Laden aller Objektidentitäten zwingend.

## 23. Structure-Export

Für jede Structure-Property:

1. Query anhand Parent-ID und Property-Mapping.
2. ORDER BY `T_Seq`, falls geordnet.
3. jede Zeile in IOM-Structure umwandeln.
4. verschachtelte Structures rekursiv ergänzen.

N+1-Queries sind für den ersten korrekten Prototyp zulässig, aber vor produktivem Release zu profilieren und bei Bedarf per Batch/Prefetch zu reduzieren.

## 24. Geometrieexport

Pipeline:

```text
PostGIS / GPKG blob
        ↓
      WKB
        ↓
LocalWkbToIomDecoder
        ↓
IOM geometry
```

`LocalWkbToIomDecoder` unterstützt nur die im Profile erlaubten WKB-Typen. Unbekannte Geometry-Typen führen zu `GeometryError`.

Keine GEOS-Pflicht.

## 25. XTF-Version

`ExportOptions.xtfVersion` ist 2.3 oder 2.4. `IlicXtfWriter` erhält diese Version.

Mapping darf nicht von der Ausgabeversion neu geplant werden; lediglich transferseitige Namens-/Dialectunterschiede werden über iox/ModelIndex behandelt.

## 26. Semantischer Roundtrip

Die zentrale Korrektheitsanforderung lautet:

```text
XTF_A
  ↓ import
DB
  ↓ export
XTF_B

semanticCanonicalize(XTF_A) == semanticCanonicalize(XTF_B)
```

Ausgenommen sind nur explizit gewählte verlustbehaftete Kompatibilitätsprofile. Im Standard-MVP gehören Kreisbögen **nicht** dazu: Arc-Geometrien müssen DB→XTF wieder als Arc-Geometrien rekonstruierbar sein. Falls später `Stroke` explizit gewählt wird, darf die semantische Vergleichslogik dafür eine dokumentierte Toleranz verwenden.

## 27. Fehler- und Recovery-Verhalten

MUST:

- Importfehler enthalten soweit möglich XTF SourceLocation, Basket, Class, Property, TID.
- DB-Fehler enthalten Table/Column und ursächlichen DB-Fehler.
- Exportfehler enthalten SQL-ID und fachliche Klasse.
- nach fehlgeschlagenem Import keine teilweise committed Daten im MVP.

## 28. Nicht in dieser Phase

Nicht in Import/Export MVP:

- Update-Operationen aus inkrementellem XTF.
- DELETE/REPLACE.
- Validierung von INTERLIS-Constraints.
- automatische Datenreparatur.
- Übersetzungs-/Language-Filter.
- Generalisierung beliebiger Java `TrafoConfig`-Varianten.
