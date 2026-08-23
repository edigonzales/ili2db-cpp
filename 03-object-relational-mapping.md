# 03 – Objekt→relationales Mapping

## 1. Ziel

Dieses Dokument ist die fachliche Kern-Spezifikation. Es definiert, welche relationale Bedeutung ein INTERLIS-Konstrukt im ersten unterstützten Mapping-Profil besitzt.

Profilname: **`ili2db-smart2-v1`**.

Der Name bedeutet nicht, dass jede historische Java-smart2-Option nachgebildet wird. Er bedeutet: Die Vererbungsgrundidee und die beobachtbare Speicherung des unterstützten Teilbereichs sind smart2-kompatibel.

## 2. Grundregeln

Jedes gespeicherte Top-Level-Objekt besitzt eine interne relationale Identität `T_Id`.

MUST:

- `T_Id` ist nicht die INTERLIS-OID.
- dieselbe Objektinstanz verwendet über eine Vererbungstabellenkette denselben `T_Id`.
- XTF-TID/OID wird separat in `T_Ili_Tid` gespeichert, wenn für die Klasse erforderlich.
- konkrete Typinformation wird über die Mappinginformation und, wo mehrere konkrete Typen in derselben Root-Tabelle liegen, über `T_Type` erhalten.

## 3. Systemspalten

| Spalte | Bedeutung | MVP |
|---|---|---|
| `T_Id` | interne relationale ID | MUST |
| `T_Ili_Tid` | INTERLIS Transfer-ID/OID | MUST, wenn OID/TID relevant |
| `T_Type` | konkreter SQL-/Ili-Typ bei polymorpher Tabelle | MUST bei Bedarf |
| `T_basket` | FK auf Basket | MUST im produktiven Profile |
| `T_datasetname` | optionale redundante Dataset-Bezeichnung | SHOULD nur wenn Java-Profile dies verlangt; Dataset primär über Basket |
| `T_Seq` | Reihenfolge in LIST/Structure Collection | MUST für geordnete Collections; für BAG MAY zur Stabilität genutzt werden |
| `T_ParentId` | generischer Parent-Link | eigener C++-Profile SHOULD ihn nicht erfinden, wenn Java-kompatible Attr-FKs möglich sind |
| `T_ParentAttr` | Parent-Attributmarker | nur falls für Java-kompatibles Structure-Mapping nötig |
| `T_ParentType` | Parent-Typmarker | nur falls für polymorphe Structure-Eltern nötig |

## 4. Klassen ohne Vererbung

INTERLIS:

```text
CLASS Building =
  name : TEXT*100;
  height : 0.0 .. 999.9;
END Building;
```

Relational:

```text
building
  T_Id          BIGINT PK
  T_Ili_Tid     ... optional/required nach OID-Regel
  T_basket      BIGINT FK
  name          VARCHAR/TEXT
  height        DECIMAL/DOUBLE je Typauflösung
```

`ClassMapping.mainTable` zeigt auf die Tabelle. Jede primitive Property hat genau ein `PropertyMapping`.

## 5. Vererbung: smart2-v1

### 5.1 Strategie

Für die erste Implementierung wird ein deterministisches smart2-kompatibles Profil verwendet:

- abstrakte Klassen werden nicht als alleinstehender konkreter Objekttyp behandelt.
- Vererbungsrelationen werden explizit in `InheritanceMapping` modelliert.
- bei „new class“-Teilen erhält eine Subklasse eine eigene Tabelle; `T_Id` ist PK/FK auf die Basistabelle.
- dort, wo mehrere konkrete Typen in einer Tabelle gespeichert werden, ist `T_Type` Pflicht.

Die genaue Entscheidung `Superclass`, `Subclass`, `NewClass`, `NewAndSubclass` darf nicht an mehreren Stellen codiert werden. `InheritancePlanningPass` berechnet sie einmal.

### 5.2 Drei Ebenen

Für:

```text
ABSTRACT CLASS A ...
CLASS B EXTENDS A ...
CLASS C EXTENDS B ...
```

muss `ClassMapping.tableChain(C)` die Tabellen in Root→Leaf-Reihenfolge liefern.

Der Import schreibt jede notwendige Tabellenzeile mit demselben `T_Id`. Der Export joint dieselbe Kette über `T_Id`.

### 5.3 Polymorphie

Ein `REFERENCE TO A` darf auf `B` oder `C` zeigen. `ReferenceMapping` muss die zulässigen konkreten Zieltabellen enthalten.

MUST:

- Zielauflösung erfolgt über Mappingkatalog, nicht anhand SQL-Tabellennamensheuristik.
- Export findet die zugehörige `T_Ili_Tid` des konkreten Zielobjekts.

## 6. Primitive Typen

### 6.1 Boolean

INTERLIS Boolean → logischer `Bool`.

- PostgreSQL: `boolean`.
- GeoPackage/SQLite: integer/boolean-affine Speicherung gemäss Dialekt, mit `0/1`.

### 6.2 Text / MTEXT

- begrenzte Länge → `Varchar(length)` wenn sinnvoll.
- unbegrenzt / sehr gross → `Text`.
- MTEXT bleibt String; keine zusätzliche Semantik im DB-Layer.

### 6.3 Numeric

`ResolvedType` bewahrt:

- min/max,
- Dezimalstellen / Genauigkeit soweit im Modell vorhanden,
- Integer-vs-Decimal-Eignung.

Mapping:

- echte Integerbereiche → `Int32` oder `Int64` logisch.
- Dezimaltypen → `Decimal(precision, scale)` wenn sicher bestimmbar.
- andernfalls `Double` nur, wenn das Modell tatsächlich floating-artige Semantik zulässt; kein stiller Precision-Verlust.

### 6.4 Formatted Types

MVP:

- bekannte Datums-/Zeitformate können in logische `Date`, `Time`, `Timestamp` abgesenkt werden.
- andere formatted types werden lexikalisch als Text gespeichert.
- Export muss den ursprünglichen lexikalischen Wert reproduzieren können.

### 6.5 Blackbox

- XML → `Xml/Text` logisch.
- Binary → `Binary`.
- GeoPackage speichert XML als TEXT und Binary als BLOB.
- PostgreSQL MAY XML als `xml` und Binary als `bytea` speichern.

## 7. Enumeration

MVP-Storage:

- Enumeration-Property wird als INTERLIS-Codepfad/Text gespeichert.
- keine DB-native Enum-Datentypen.

`T_ILI2DB_ENUM` wird verwendet, wenn der unterstützte Java-Kompatibilitätsfall Enumeration-Metadaten erwartet.

Nicht MVP:

- zusätzliche `_txt`-Display-Spalten,
- Beautification,
- ITF-Code,
- mehrsprachige Display-Namen.

## 8. OID und Transfer-ID

### 8.1 Interne und externe Identität

```text
T_Id       = DB-interne Identität
T_Ili_Tid  = INTERLIS OID/TID
```

MUST:

- `T_Ili_Tid` ist innerhalb des fachlich erforderlichen Scopes eindeutig.
- UUIDOID wird validiert/normalisiert ohne ilivalidator-Abhängigkeit.
- Text-/Numeric-OIDs werden verlustfrei als String oder passendem logischen Typ gespeichert; Profile bevorzugt Text für maximale Interoperabilität, ausser UUID.

PostgreSQL:

- UUIDOID SHOULD `uuid` nutzen.

GeoPackage:

- UUIDOID als TEXT.

## 9. Structures / Composition

### 9.1 Default: relational, nicht flatten

Eine Structure wird im ersten Profile als eigene relationale Tabelle gespeichert. Kein automatisches „expand structure“.

Gründe:

- beliebige Kardinalität,
- Unterstrukturen,
- Vererbung von Structures,
- einheitlicher Import/Export,
- weniger Sonderfälle.

### 9.2 Parent-Bezug

Für ein Structure-Attribut `owner.address` muss die Structure-Zeile eindeutig kennen:

- Parent-`T_Id`,
- definierendes Parent-Attribut,
- bei LIST: Position,
- bei polymorphem Parent ggf. Parent-Typ.

Der konkrete SQL-Aufbau muss Java-kompatible Metadaten berücksichtigen. Das Mapping-IR modelliert dies unabhängig davon als:

```cpp
struct ParentLinkMapping {
    TableId parentTable;
    PropertyId ownerProperty;
    ColumnId parentIdColumn;
    std::optional<ColumnId> parentAttributeColumn;
    std::optional<ColumnId> parentTypeColumn;
    std::optional<ColumnId> sequenceColumn;
};
```

### 9.3 0..1 Structure

Auch 0..1 wird im Default-Profile relational gespeichert. Flattening wird später als optionaler Profile ergänzt, nicht im MVP.

### 9.4 BAG/LIST OF Structure

- jede Structure-Instanz → eine Zeile.
- LIST → `T_Seq` zwingend.
- BAG → Reihenfolge semantisch irrelevant; `T_Seq` darf intern für deterministischen Export vorhanden sein, darf aber nicht als fachliche Reihenfolge interpretiert werden.

## 10. BAG/LIST OF primitive

MVP: **Secondary Collection Table**.

Beispiel:

```text
CLASS A =
  tags : LIST {0..*} OF TEXT*30;
END A;
```

Relational:

```text
a
  T_Id ...

a_tags
  T_Id       BIGINT PK       -- row identity
  a_ref      BIGINT FK → a.T_Id
  T_Seq      BIGINT
  tags       VARCHAR(30)
```

MUST:

- keine PostgreSQL-Arrays im ersten kompatiblen Profile.
- keine JSON-Coalescing-Abkürzung.
- LIST-Reihenfolge erhalten.

Damit verhält sich PostgreSQL gleich wie GeoPackage.

## 11. REFERENCE TO

`ReferenceType` wird als explizites `ReferenceMapping` modelliert.

### 11.1 Interne Referenz

Bevorzugter Storage:

- SQL-internes `T_Id` als FK, wenn Ziel eindeutig relational auflösbar ist.

Zur Exportzeit:

- SQL-ID → Zielobjekt → `T_Ili_Tid`.

### 11.2 Externe Referenz

Bei `EXTERNAL` darf das Ziel ausserhalb des importierten Datenbestands liegen.

MVP-Strategie:

- externe Referenz speichert die referenzierte INTERLIS-OID lexikalisch.
- kein FK-Zwang.

Später kann ein optimierter dualer Storage hinzukommen.

### 11.3 Forward References

Importer darf eine Referenz sehen, bevor das Ziel importiert ist.

MUST:

- `IdentityMap` kennt bekannte OID→SQL-ID.
- ungelöste interne Referenzen landen in `DeferredReferenceQueue`.
- Queue wird spätestens beim Basket-/Transferende aufgelöst.
- nicht auflösbare interne Referenz ist Fehler, sofern Profile keine externe Referenz erlaubt.

## 12. Associations und Roles

### 12.1 Lightweight Association

Wenn die Association transferseitig embedded/lightweight ist und keine eigene relationale Identität benötigt:

- keine Association-Haupttabelle.
- relevante Rolle wird als Reference-Column am passenden Objekt abgebildet.
- `PropertyMapping` bleibt trotzdem als Rolle gekennzeichnet.

### 12.2 Association mit eigenen Attributen

MUST eigene Tabelle erhalten:

```text
association_table
  T_Id
  T_basket
  role_a_ref
  role_b_ref
  association_attribute...
```

Auch wenn XTF die Link-Information embedded darstellt, muss `EventImporter` daraus eine Association-Row erzeugen können.

### 12.3 Aggregation und Composition

`Role::Strongness` wird im IR bewahrt.

MVP:

- relationale Speicherung folgt Referenz-/Association-Mapping.
- Strongness beeinflusst Transfer-/Ownership-Semantik und Delete-Plan später.
- keine automatische Cascade-Delete-Semantik als INTERLIS-Validator-Ersatz.

### 12.4 Ordered Role

Wenn eine Rolle geordnet ist, muss Order-Position gespeichert werden. `ReferenceMapping` besitzt dafür optional `orderColumn`.

## 13. Geometrien

### 13.1 Grundmapping

| INTERLIS | Storage im Standardprofil |
|---|---|
| COORD | Point |
| MULTICOORD | MultiPoint |
| POLYLINE nur mit Geraden | LineString |
| POLYLINE mit zulässigen ARC-Segmenten | CompoundCurve (mit LineString-/CircularString-Komponenten) |
| DIRECTED POLYLINE | wie POLYLINE + Transfersemantik |
| MULTIPOLYLINE nur linear | MultiLineString |
| MULTIPOLYLINE mit Kurven | MultiCurve |
| SURFACE/AREA nur linear | Polygon |
| SURFACE/AREA mit Kurven | CurvePolygon |
| MULTISURFACE/MULTIAREA nur linear | MultiPolygon |
| MULTISURFACE/MULTIAREA mit Kurven | MultiSurface |

### 13.2 Arcs

Erster Profile:

- Kreisbögen werden **verlustfrei erhalten**.
- Der Mapper entscheidet anhand der erlaubten Line Forms, ob eine lineare oder curved DB-Geometrie benötigt wird.
- PostgreSQL nutzt die nativen SQL/MM-/PostGIS-Kurventypen.
- GeoPackage nutzt die standardisierte Non-Linear Geometry Types Extension.
- Es gibt im Standardprofil keine Arc-Toleranz und keine Segmentierung.
- `Stroke` wird nur als spätere explizite Kompatibilitätsoption vorgesehen, z.B. für Clients ohne Curve-Support.

Damit bleiben PostgreSQL und GeoPackage im fachlichen Modell gleichartig, ohne Geometrieinformation zu verlieren.

### 13.3 Surface und Area

Der DB-Storage ist Polygon-artig. Der Mapper muss trotzdem wissen, ob das INTERLIS-Attribut Surface oder Area war, damit XTF korrekt aufgebaut wird.

`GeometryMapping.interlisKind` bleibt deshalb erhalten.

### 13.4 2D / 3D

`GeometryInfo.dimension` ist 2 oder 3.

MUST:

- kein stilles Droppen von Z.
- Backendtyp und WKB-Dimension stimmen mit Mapping überein.

### 13.5 Mehrere Geometry-Attribute

PostgreSQL kann mehrere Geometry-Columns in einer Tabelle tragen.

GeoPackage wird im ersten interoperablen Profile konservativ behandelt:

- eine primäre Geometry-Spalte pro Feature Table.
- weitere Geometry-Attribute → Secondary Geometry Tables.

Der Planner erhält diese Fähigkeit über `BackendCapabilities`.

## 14. CRS

MVP:

- EPSG-basiert.
- `GeometryMapping.srid` muss beim Schema-Create eindeutig sein.
- wenn das Modell die CRS-Information nicht eindeutig liefert, ist `--default-crs EPSG:<code>` zulässig.

Nicht stillschweigend `0` oder `-1` verwenden, wenn eine fachliche CRS erwartet wird.

Deferred generics / Multi-SRS werden später ergänzt. Das IR ist bereits darauf vorbereitet:

```cpp
struct CrsBinding {
    std::string authority;
    int code;
    std::optional<DomainId> genericDomain;
};
```

## 15. Transiente und abgeleitete Properties

- `Transient` → nicht persistent und nicht importiert.
- derived/view-only Property → nur speichern, wenn sie tatsächlich im Transfer vorkommt und Profile dies explizit erlaubt.
- der Mapper darf nie eine transiente Property als Pflichtspalte erzeugen.

## 16. Views

MVP des ersten stabilen Releases: **nicht allgemein unterstützt**.

Transferable Views in View Topics werden in einer späteren Phase als eigener `ClassKind::View`-Fall aufgenommen. Grund: Java ili2db enthält zusätzliche Regeln, und Views sind nicht nötig, um zuerst den Kern für Datenmodelle stabil zu machen.

Der Planner muss bei einem transferrelevanten View im MVP mit `UnsupportedFeature` abbrechen.

## 17. Naming

### 17.1 Stabilität

Die gleiche Modell-/Profilkombination muss identische SQL-Namen liefern.

### 17.2 Registry

`NameRegistry` führt getrennte Namensräume:

- Tables,
- Columns pro Table,
- Indices/Constraints.

### 17.3 Kollisionen

Ablauf SHOULD:

1. bevorzugter unqualifizierter Name,
2. Topic-/Model-Qualifikation bei Kollision,
3. deterministische Kürzung,
4. deterministischer Suffix bei verbleibender Kollision.

Die endgültige Ili↔SQL-Zuordnung wird persistiert. Export verlässt sich auf diese Zuordnung, nicht darauf, die Naming-Funktion nochmals exakt auszuführen.

## 18. Metadata-Plan

Für jede Mappingentscheidung erzeugt der Planner eine persistierbare Beschreibung:

- Ili-Klasse ↔ SQL-Tabelle,
- Ili-Property ↔ SQL-Spalte/Secondary Table,
- Vererbung,
- Trafo-/Profile-Information,
- Geometry-/FK-/OID-Properties,
- Modellquellen.

## 19. Invarianten des `RelationalModel`

`MappingValidator` MUST mindestens prüfen:

1. jede `TableId` ist eindeutig.
2. jeder Tabellenname ist im Schema eindeutig.
3. jeder Column-Name ist in seiner Tabelle eindeutig.
4. jede persistierte transferierbare Property besitzt genau ein vollständiges Mapping.
5. keine transiente Property besitzt Mapping.
6. jede FK-Referenz zeigt auf existierende Tabelle/Spalte.
7. jede Vererbungskette ist azyklisch.
8. ein `ClassMapping` besitzt eine eindeutige Tabellenkette.
9. jedes `T_Type` hat eine definierte Menge von Discriminator-Werten.
10. jede LIST-Collection besitzt eine Sequence-Abbildung.
11. jede Structure-Row besitzt einen Parent-Link.
12. jede interne Referenz besitzt einen resolvierbaren Zielmapping-Typ.
13. jede Geometry besitzt Dimension und CRS-Entscheid.
14. alle Mapping-IDs sind stabil serialisierbar.

Ein invariant-verletzendes Mapping darf niemals bis zum DDL-Generator gelangen.
