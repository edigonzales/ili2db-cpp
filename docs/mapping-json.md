# Canonisches JSON von `inspect-mapping`

Status: **normativ für den Golden-Test-Vertrag**  
Stand: 2026-08-23  
Phase: 2

## 1. Zweck

`ili2pg inspect-mapping --model A.ili [--backend postgres|gpkg]
[--format canonical-json]` schreibt die kanonische JSON-Beschreibung des
geplanten `RelationalModel` nach stdout. Für jeden positiven Phase-2-Fall
(`test/cases/2xx/`) ist die Ausgabe je Backend als reviewed Golden
`expected-mapping-postgres.json` / `expected-mapping-gpkg.json` gespeichert
und wird byte-identisch verglichen.

Vertragsanforderungen (07 §5): keine Pointer/Adressen, keine Build-Pfade,
stabile ID-/Objektreihenfolge, `BackendCapabilities` explizit,
Profile-Version enthalten. Golden-Updates sind bewusste Review-Schritte;
Tests vergleichen nur, sie regenerieren nie.

## 2. Aufbau

```text
{
  "format": "ili2db-inspect-mapping",
  "formatVersion": 1,
  "profile": "ili2db-smart2-v1",
  "backend": { BackendCapabilities },
  "tables": [ TableEntry ],
  "classes": [ ClassEntry ],
  "properties": [ PropertyEntry ],
  "metadataPlan": { "profile": …, "settings": [[k, v], …] }
}
```

BackendCapabilities: `backendId`, `maxIdentifierLength`,
`supportsMultipleGeometryColumns`, `supportsNativeUuid`, `supportsArrays`,
`supportsJson`, `supportsCurvedGeometry`,
`curvedGeometryRequiresExtensionRegistration`.

TableEntry: `id` (Klassen-FQN), `sqlName`, `kind`
(`object|association|structure|primitiveCollection|secondaryGeometry|
metadata`), `mappedClass` (FQN|null), `mainTable` (null für Haupttabellen),
`columns`, `foreignKeys`, `indexes`.

ColumnEntry: `id` (`<TableId>.<sqlName>`), `sqlName`, `logicalKind`
(`boolean|int32|int64|decimal|double|string|uuid|date|time|timestamp|
binary|xml|geometry`), `source` (`{"system":"internalId|iliTid|…"}` oder
`{"property":{"path":"p:FQN"}}`), `nullable`, `primaryKey`, `maxLength`,
`decimal` (`{"precision","scale"}`|null), `geometry` (null in Phase 2).

ClassEntry: `classId`, `mainTable`, `inheritance` (`strategy`, `baseClass`,
`tableChain`, `discriminatorValue`), `oid` (`{"column","domain","uuid"}`
|null), `properties` (PropertyMappingIds), `topLevelTransferable`.

PropertyEntry (Phase 2: nur `kind:"scalar"`): `id` (Property-FQN),
`property`, `path` (kanonischer PropertyPath-Key), `table`, `column`,
`scalarKind`.

## 3. Phase-3-Semantik (smart2-v1, gepinnte Baseline)

Profile-Entscheide: `docs/decisions/ADR-0001-smart2-v1-profile.md`.

- **Property-Mapping-IDs**: `<PropertyFqn>@<TableId>`
  (polymorphe Referenzen: zusätzlich `+<Zielklasse>`), da smart2 dieselbe
  Property in mehrere Tabellen kopiert. Bewusste Golden-Änderung gegenüber
  Phase 2.
- **Vererbung**: konkrete Klassen → eigene Tabelle (`newAndSubclass`);
  abstrakte Klassen → keine Tabelle (`subclass`); die Attribute **aller**
  Vorfahren werden kopiert (eigene zuerst, dann direkter Parent aufwärts).
  Keine Shared-ID-FK-Ketten; `T_Type`-Mechanik implementiert, aber im
  Standardprofil inaktiv.
- **Structures**: eine Tabelle pro konkreter Structure-Klasse;
  Parent-Spalten pro (Owner-Tabelle, Attribut) `<parenttabelle>_<attribut>`
  (FK, nullable); `T_Seq` (nullable); Attribute der Structure-Kette
  (eigene zuerst, abstrakte Basen kopiert). Polymorphe/ rekursive
  Structure-Attribute → fail closed.
- **Collections**: Tabelle pro (Owner, Attribut-Pfad) mit `T_Id`,
  `T_basket`, `T_Seq`, Parent-Spalte (FK, NOT NULL), Wert-Spalte
  (Attributname). Referenz-Elemente: Int64+FK bei einem Ziel, sonst
  String.
- **Referenzen/Rollen**: intern mit genau einem Ziel → eine FK-Spalte
  (Attribut-/Rollenname); polymorph → eine FK-Spalte pro konkretem Ziel
  `<name>_<zieltabelle>`; extern → varchar(255) ohne FK (bewusste
  Profil-Abweichung vom Java-Default, siehe ADR-0001); ordered →
  `<rolle>_T_Seq` wenn die Gegenrolle ordered ist. Nullability:
  Assoziationsrollen NOT NULL, eingebettete Rollen nach Kardinalität,
  Referenzattribute nullable. `strongness` ist Teil des ReferenceMapping.
- **Lightweight-Assoziationen** (binär, ohne Attribute, nicht beidseitig
  mehrwertig): keine Tabelle; genau eine Rolle (die erste mit max ≤ 1)
  wird in die Klasse der Gegenrolle eingebettet.
- **Naming**: SQL-Reserved-Words (Java-Keyword-Union der Baseline)
  erhalten das Präfix `a`; gilt für Tabellen-/Spaltennamen, nicht für
  Parent-Spalten und Systemspalten.
- `metadataPlan` enthält zusätzlich `classNames`, `attributeNames` und
  `inheritance`-Records (3E).
- **Oracle**: `ili2db_oracle_compare` vergleicht Java-`--schemaimport`
  gegen den C++-Plan (30/30 Fälle grün; eine dokumentierte
  Profil-Abweichung).

## 4. Phase-4-Semantik (Geometrie und CRS, gepinnte Baseline)

Profile-Entscheide: `docs/decisions/ADR-0002-geometry-crs-profile.md`.

- **Storage-Kinds** (`geometry.storageKind` in der Spalte, `storageKind`
  im GeometryMapping): Point/MultiPoint; LineString oder CompoundCurve
  (nach `hasArcs` der erlaubten Line-Forms); MultiLineString/MultiCurve;
  Polygon/CurvePolygon; MultiPolygon/MultiSurface. `interlisKind` bleibt
  erhalten (SURFACE vs. AREA), `dimension` = 2|3, `crs` =
  `{authority, code}`, `arcStorage` = `preserveCurves` (kein Stroking).
- **CRS** (nie still 0/-1): `!!@ epsg=<code>` auf Koordinatendomäne/
  Klasse/Modell, dann `--default-crs EPSG:<code>`, sonst
  `UnsupportedFeature`.
- **Secondary Geometry Tables** (GeoPackage: eine Geometriespalte pro
  Tabelle): weitere Geometry-Properties → Tabellen mit `T_Id` als PK+FK
  (1:1) auf die Haupttabelle, `mainTable` gesetzt, `kind` =
  `secondaryGeometry`.
- **WKB-Konventionen** (lokale Codecs `ili2db::geometry`, kein GEOS):
  2D-Typen 1–12, linear Z = 1000+Typ, curved Z = 3000+Typ; Decoder
  akzeptiert zusätzlich XDR, EWKB (SRID/Z/M) und die 2000er-Offsets;
  Bögen verlustfrei als CircularString/CompoundCurve, nie gestrokt.
- **GeoPackageBinary** (`ili2db::gpkg::GeoPackageGeometryCodec`, reiner
  Bytecodec): Magic "GP", Version 0, Byte-Order-/Envelope-Flags, SRID,
  Envelope XY/XYZ/XYM/XYZM; strikte Header-Validierung.

## 5. Phase-2-Semantik (gepinnte Baseline)

- Systemspalten: `t_id` (int64, PK, NOT NULL), `t_basket` (int64, NOT NULL,
  nur bei `persistBasket`), `t_ili_tid` (nur bei `persistTransferIds` und
  vorhandener Topic-OID; unbounded `string`, auf PostgreSQL bei UUIDOID
  nativ `uuid`). Kleinschreibung ist seit Phase 5 die Java-Katalogform
  (ADR-0003) — vorher dokumentierte Schreibweise `T_Id`/`T_basket`/
  `T_Ili_Tid` entfällt.
- Primitive Typen: Boolean→`boolean`; Integer→`int32`/`int64` nach
  Wertebereich; Decimal→`decimal(p,s)`; unbounded NUMERIC→`double`;
  TEXT/MTEXT/NAME→`string` (+`maxLength`); Enumeration→`string` (Code als
  Text); XML→`xml`; BINARY→`binary`; FORMATTED mit erkannter
  Date/Time/DateTime-Semantik→`date`/`time`/`timestamp`, sonst lexikalisch
  `string`.
- Naming: lowercased, Kollisionen deterministisch über
  Topic-/FQN-Qualifikation und numerische Suffixe, Trunkierung auf das
  Backend-Limit (63). Systemspaltennamen (`t_id`, …) bleiben reserviert und
  werden nicht umbenannt.
- Nicht unterstützte Konstrukte (Vererbung, Structures, Collections,
  Referenzen, Assoziationen, Views, Geometrien) scheitern geschlossen mit
  `UnsupportedFeature` inkl. Klassen-/Property-Kontext — kein halbes
  Mapping.
