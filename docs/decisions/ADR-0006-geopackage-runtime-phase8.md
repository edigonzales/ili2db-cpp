# ADR-0006 – GeoPackage-Runtime (Phase 8)

Status: akzeptiert
Datum: 2026-08-25
Phase: 8

## Kontext

Phase 8 bringt das bestehende Mapping und die Importlogik auf
GeoPackage/SQLite (06 §Phase 8; „dieselbe Importlogik, keine
Mapping-Sonderlogik im Backend“). Die gepinnte Java-Version wurde für
die gpkg-Systemtabellen konsultiert, die Implementierung folgt aber dem
OGC-GeoPackage-1.3-Kern (05 §6.2/§6.3).

## Entscheidungen

1. **GeoPackage-1.3-Container**: `application_id = 0x47504B47` („GPKG“),
   `user_version = 10300`, Tabellen `gpkg_spatial_ref_sys`,
   `gpkg_contents`, `gpkg_geometry_columns`, `gpkg_extensions`;
   `PRAGMA foreign_keys = ON` pro Verbindung. Fremde SQLite-Dateien
   werden nie überschrieben (`verifyExisting`, 05 §6.2).
2. **Typmapping** (05 §6.4): BOOLEAN → INTEGER 0/1; Int32/Int64 →
   INTEGER; Double → REAL; Decimal → TEXT (verlustfrei, textgebunden);
   Varchar/Text/Uuid/Date/Time/Timestamp/Xml → TEXT; Binary → BLOB;
   Geometry → BLOB (GeoPackageBinary). `t_id` als
   `INTEGER PRIMARY KEY AUTOINCREMENT`; der Import schreibt explizite
   IDs (SQLite akzeptiert das; Autoinkrement ist Fallback).
3. **Eine Geometriespalte pro Feature-Tabelle** (05 §6.6): die erste
   Geometry-Property liegt in der Haupttabelle, weitere in
   Secondary-Geometry-Tabellen (T_Id = PK+FK, 1:1). Der Import schreibt
   diese Zeilen über die bestehenden `GeometryMapping`s; der
   ObjectRowEncoder bleibt backendneutral (GeometryValueBinder).
4. **GeometryValueBinder-Interface** (Transfer-Schicht): das
   Encoding der kanonischen GeometryValue in DbValue ist
   backend-spezifisch — PostGIS bindet binäres WKB mit
   `ST_SetSRID(ST_GeomFromWKB(...))`, GeoPackage bindet den
   GeoPackageBinary-Blob des lokalen Codecs (Flags ohne Envelope).
5. **Nicht-lineare Geometrietypen**: `gpkg_geometry_columns` mit den
   erweiterten Typnamen (CIRCULARSTRING/COMPOUNDCURVE/CURVEPOLYGON/
   MULTICURVE/MULTISURFACE) plus `gpkg_extensions`-Zeilen
   (`gpkg_geom_<name>`, definition `.../extension_geometry_types`,
   scope read-write). Arc-Roundtrip durch ogrinfo unabhängig
   verifiziert.
6. **SRS**: nur EPSG-Bindungen (der Planner erzwingt CRS bereits);
   `ensureSrs` legt Zeilen mit `definition='undefined'` an — echte
   WKT-Definitionen brauchen eine EPSG-Registry-Integration
   (Post-MVP). GDAL/ogrinfo toleriert das.
7. **GpkgIdGenerator**: deterministischer In-Memory-Zähler, initialisiert
   über eine Query auf das Maximum aller Objekttabellen-`t_id`
   (eine Abfrage, Re-Import-kollisionsfrei).
8. **MetadataRepository** mit `MetadataDialect::GeoPackage`: identische
   `t_ili2db_*`-Layouts wie PostgreSQL, ohne Schema-Qualifizierung.
9. **Export bleibt Phase 9**: `ili2gpkg export` scheitert geschlossen
   mit klarem Hinweis.

## Interoperabilitätsauswirkung

- Die erzeugte Datei wird von GDAL/ogrinfo (unabhängiger C/C++-Reader)
  und von einem Python-sqlite3-Strukturprüfer als gültiger
  GeoPackage-1.3-Container erkannt.
- Arc-Geometrien bleiben als echte Kurven erhalten (ogrinfo:
  `COMPOUNDCURVE (CIRCULARSTRING (...))` mit exaktem Kontrollpunkt).
- Java-Cross-Tests für GeoPackage folgen mit Phase 9 (Export/
  Cross-Compatibility).

## Testfälle

`gpkg_import_test` (Container-Metadaten, Import, Referenzen,
Structures/Collections, verlustfreier Arc-Roundtrip durch den Codec,
verifyMapping), `run-gpkg-integration.sh` (CLI create+import,
unabhängige Python-Validierung, ogrinfo-Container- und
Kurvenvalidierung, Fremddatei-Schutz).
