# 09 – Feature-Matrix

## 1. Bedeutung

- **MVP**: muss für ersten produktiven Release funktionieren.
- **Post-MVP**: Architektur muss vorbereitet sein, Implementierung folgt später.
- **Out**: bewusst nicht Bestandteil dieses Projekts bzw. dieser Produktlinie.

## 2. Sprache / Transfer

| Feature | Status | Bemerkung |
|---|---|---|
| INTERLIS 2.3 | MVP | Compiler via ilic-fork |
| INTERLIS 2.4 | MVP | inklusive relevanter Multi-Typen |
| XTF 2.3 read/write | MVP | via iox-cpp |
| XTF 2.4 read/write | MVP | via iox-cpp |
| INTERLIS 1 | Out initial | möglicher eigener späterer Track |
| ITF | Out initial | nicht durch iox-cpp Kern abgedeckt |
| ilivalidator | Out | explizit nicht Teil von ili2db-cpp |
| XML-Schema/XSD-Erzeugung | Out | Compiler-/anderes Toolthema |

## 3. Modellkonstrukte

| Feature | Status | Storage |
|---|---|---|
| CLASS | MVP | object table(s) |
| ABSTRACT CLASS | MVP | inheritance mapping |
| EXTENDS | MVP | smart2-v1 |
| STRUCTURE | MVP | relationale Structure Table |
| STRUCTURE 0..1 | MVP | relational, nicht flatten |
| BAG/LIST OF STRUCTURE | MVP | Structure Table + parent + seq |
| primitive BAG/LIST | MVP | Secondary Collection Table |
| ASSOCIATION normal | MVP | Association Table |
| lightweight association | MVP | embedded reference mapping |
| association attributes | MVP | Association Table |
| aggregation | MVP | Strongness erhalten |
| composition | MVP | Strongness erhalten |
| ordered role | MVP | order column |
| REFERENCE TO | MVP | internal SQL id / external TID |
| polymorphic reference | MVP | target mapping set |
| transient attribute | MVP | nicht persistent |
| transferable VIEW | Post-MVP | eigener ClassKind |
| Graphics | Out initial | nicht Kern des Datentransfers |
| Functions/Expressions | Out initial | nur soweit Typauflösung sie benötigt |

## 4. Datentypen

| Typ | Status | Bemerkung |
|---|---|---|
| BOOLEAN | MVP | native/logisch boolean |
| TEXT/MTEXT | MVP | varchar/text |
| NUMERIC integer | MVP | int32/int64 |
| NUMERIC decimal | MVP | decimal |
| ENUM | MVP | Code als Text |
| FORMATTED | MVP eingeschränkt | bekannte Date/Time oder lexikalisch Text |
| UUIDOID | MVP | PG uuid, GPKG text |
| Text/Numeric OID | MVP | verlustfrei |
| XML blackbox | MVP | XML/Text |
| Binary blackbox | MVP | bytea/BLOB |
| BasketType/ClassType/AttributePathType als Datenwert | Post-MVP | zunächst fail closed wenn transferrelevant |
| EnumTreeValue | Post-MVP | falls nicht durch Enum-Textpfad abgedeckt |

## 5. Geometry

| Typ | Status |
|---|---|
| COORD 2D | MVP |
| COORD 3D | MVP |
| MULTICOORD | MVP |
| POLYLINE | MVP |
| DIRECTED POLYLINE | MVP, Storage LineString |
| MULTIPOLYLINE | MVP |
| SURFACE | MVP |
| AREA | MVP |
| MULTISURFACE | MVP |
| MULTIAREA | MVP |
| Kreisbögen verlustfrei erhalten | MVP |
| native curved PostGIS geometry (`CIRCULARSTRING`/`COMPOUNDCURVE`/`CURVEPOLYGON`) | MVP |
| native curved GeoPackage geometry via Non-Linear Geometry Types Extension | MVP |
| Arcs stroken als explizites Kompatibilitätsprofil | Post-MVP |
| custom line forms | Post-MVP / fail closed wenn nicht stroke-bar |
| line attributes | Post-MVP, sofern nicht verlustfrei im Standardmapping darstellbar |
| multiple geometry attrs PG | MVP |
| multiple geometry attrs GPKG | MVP via Secondary Tables |
| EPSG CRS | MVP |
| default CRS override | MVP |
| deferred generic / multi-SRS | Post-MVP |
| nicht-EPSG CRS | Post-MVP |

## 6. Relationales Mapping

| Feature | Status |
|---|---|
| `T_Id` | MVP |
| `T_Ili_Tid` | MVP |
| `T_Type` | MVP |
| `T_basket` | MVP |
| Dataset-Metadaten | MVP |
| `T_Seq` | MVP |
| FKs | MVP |
| FK-Indizes | MVP optional/Default profile |
| PostGIS-GiST-Geometrie-Indizes | Post-MVP | IR/DDL vorbereitet (`IndexKind::Spatial`); Planung folgt mit expliziter Option (ADR-0003) |
| Unique constraints aus INTERLIS | Post-MVP |
| Numeric checks | Post-MVP |
| Text checks | Post-MVP |
| Mandatory DB checks jenseits NOT NULL | Post-MVP |
| type constraints | Post-MVP |
| PostgreSQL arrays | nicht im MVP-Profile |
| JSON coalescing | nicht im MVP-Profile |
| Structure expansion | nicht im MVP-Profile |
| Catalogue ref coalescing | Post-MVP |
| Multilingual/localised expansion | Post-MVP |

## 7. Vererbung

| Profil | Status |
|---|---|
| smart2-v1 erzeugen | MVP |
| smart2-kompatible Java DB lesen | MVP für getestete Fälle |
| smart1 erzeugen | Post-MVP |
| smart1 Java DB lesen | Post-MVP |
| inheritance off/no-smart | Post-MVP |
| beliebige `T_ILI2DB_TRAFO`-Kombination | nicht versprochen |

## 8. Metadaten

Lesen „ja“ gilt für das unterstützte Compatibility-Set; die Reader
entstehen schrittweise: Phase 5 liest SETTINGS, CLASSNAME, ATTRNAME,
INHERITANCE, TABLE_PROP und MODEL zurück (Roundtrip direkt nach Create);
TRAFO, COLUMN_PROP, BASKET und DATASET folgen in Phase 6/7. „tolerant“
bedeutet: unbekannte, nicht mappingkritische Tabellen dürfen existieren.
Mappingkritische unbekannte Tags führen zu fail closed.

| Tabelle | Schreiben | Lesen | MVP |
|---|---:|---:|---:|
| `T_ILI2DB_MODEL` | ja | ja | ja |
| `T_ILI2DB_SETTINGS` | ja | ja | ja |
| `T_ILI2DB_INHERITANCE` | ja | ja | ja |
| `T_ILI2DB_CLASSNAME` | ja | ja | ja |
| `T_ILI2DB_ATTRNAME` | ja | ja | ja |
| `T_ILI2DB_TRAFO` | ja | ja | ja |
| `T_ILI2DB_COLUMN_PROP` | ja | ja | ja |
| `T_ILI2DB_TABLE_PROP` | ja | ja | ja |
| `T_ILI2DB_BASKET` | ja | ja | ja |
| `T_ILI2DB_DATASET` | ja | ja | ja |
| `T_ILI2DB_ENUM` | nach Bedarf | nach Bedarf | Teil-MVP |
| `T_ILI2DB_IMPORT*` | nein | tolerant | Post-MVP |
| `T_ILI2DB_META_ATTRS` | nein | tolerant | Post-MVP |
| `T_ILI2DB_NLS` | nein | tolerant | Post-MVP |

„tolerant“ bedeutet: unbekannte, nicht mappingkritische Tabellen dürfen existieren. Mappingkritische unbekannte Tags führen zu fail closed.

## 9. Operationen

Stand Phase 8: PostgreSQL create/import/export vollständig (Phase 5–7),
GeoPackage create/import (Phase 8), GeoPackage-Export folgt in Phase 9.

| Operation | PostgreSQL | GeoPackage |
|---|---|---|
| inspect model | MVP | MVP |
| inspect mapping | MVP | MVP |
| create schema | MVP | MVP |
| import XTF | MVP | MVP |
| export XTF | MVP | MVP |
| update | Post-MVP | Post-MVP |
| replace | Post-MVP | Post-MVP |
| delete dataset | Post-MVP | Post-MVP |
| schema migration | Out initial | Out initial |
| validate | Out | Out |

## 10. Backends

| Backend | Status |
|---|---|
| PostgreSQL/PostGIS | MVP, zuerst |
| GeoPackage/SQLite | MVP, nach PG Roundtrip |
| DuckDB | Out initial; könnte später auf Core aufsetzen |
| H2 | Out |
| Oracle | Out |
| SQL Server | Out |
| MySQL/MariaDB | Out |
| FileGDB | Out |

## 11. Interoperabilität

| Richtung | Status |
|---|---|
| C++ create/import → C++ export | MUST |
| Java ili2pg supported profile → C++ export | MUST für deklarierte Fälle |
| C++ PG create/import → Java ili2pg export | MUST für deklarierte Fälle |
| Java ili2gpkg supported profile → C++ export | MUST für deklarierte Fälle |
| C++ GPKG create/import → Java ili2gpkg export | MUST für deklarierte Fälle |
| beliebige historische ili2db DB | nicht versprochen |

## 12. Packaging

| Feature | Status |
|---|---|
| CMake install package | MVP |
| Linux/macOS/Windows native build | MVP |
| vcpkg | SHOULD bis 1.0 |
| Homebrew package | optional |
| WASM | Out initial; Post-1.0-Track für gpkg/duckdb vorbereitet (10-open-decisions §19), PG-WASM out |
| C API | Post-MVP nur bei konkretem Bedarf |

