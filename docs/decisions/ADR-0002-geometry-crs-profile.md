# ADR-0002 – Geometrie- und CRS-Profil (Phase 4)

Status: akzeptiert
Datum: 2026-08-23
Phase: 4

## Kontext

INTERLIS-Geometrien (COORD bis MULTIAREA, 2D/3D, Kreisbögen) müssen
verlustfrei in das relationale Mapping einfliessen, ohne DB-Zugriff
(Phase 4) und ohne GEOS. Die Java-Referenz wurde als Oracle für die
Schema-Entscheidungen verwendet; für die WKB-Repräsentation ist die
C++-Konvention eigenständig definiert (Java strokt Bögen beim
Schema-Import, das C++-Profil bewahrt sie nativ).

## Entscheidungen

1. **Storage-Kinds**: COORD→Point, MULTICOORD→MultiPoint; POLYLINE/
   DIRECTED POLYLINE→LineString (nur STRAIGHTS) bzw. CompoundCurve
   (ARCS erlaubt); MULTIPOLYLINE→MultiLineString/MultiCurve;
   SURFACE/AREA→Polygon/CurvePolygon; MULTISURFACE/MULTIAREA→
   MultiPolygon/MultiSurface. Die Entscheidung folgt den erlaubten
   Line-Forms des Modells (`GeometryInfo.hasArcs`), nicht den Instanzen.
2. **CRS-Bindung** (03 §14, nie still 0/-1):
   1. `!!@ epsg=<code>` als Meta-Attribut der Koordinatendomäne, der
      besitzenden Klasse oder des Modells (Konvention der gepinnten
      ilic-Baseline; Java nutzt stattdessen sein CRS-Registry und
      `--defaultSrsCode` — der Oracle läuft deshalb mit
      `--defaultSrsCode` aus der Modell-Konvention).
   2. `MappingOptions.defaultCrs` (CLI `--default-crs EPSG:<code>`).
   3. sonst `UnsupportedFeature` mit handlungsorientierter Meldung.
3. **Eine Geometriespalte pro Tabelle auf GeoPackage**: die erste
   Geometry-Property liegt in der Haupttabelle; weitere erhalten
   Secondary-Geometry-Tabellen (T_Id = PK + FK auf die Haupttabelle,
   1:1, Java-`singleGeom`-Regel). PostgreSQL trägt mehrere
   Geometriespalten pro Tabelle.
4. **Verlustfreie WKB-Codecs** (lokal, kein GEOS):
   - `IomToWkbConverter`: SQL/MM-Typen 8–12 (CircularString,
     CompoundCurve, CurvePolygon, MultiCurve, MultiSurface); Bögen
     werden nie gestrokt; reine Geraden bleiben linear; reine Bögen →
     CircularString; gemischt → CompoundCurve. 3D-Codes: linear
     1000+Typ (ISO), curved 3000+Typ (SQL/MM).
   - `WkbToIomDecoder`: akzeptiert linear + curved, 2D/3D, NDR/XDR,
     ISO-Z-Offsets (1000/2000/3000) und EWKB (SRID/Z/M-Flags);
     Ausgabe im iox-IOM-Modell (COORD/ARC mit C1/C2/C3+A1/A2/A3,
     POLYLINE/sequence/segment, SURFACE/boundary/interior). Malformed
     Input → `GeometryError`.
   - iox `IomGeometryConverter::toWkb` strokt Bögen (`arcsApproximated`)
     und wird nicht für die verlustfreie Speicherung verwendet; der
     Decoder akzeptiert dessen lineare Ausgabe (Interoperabilität).
5. **GeoPackageGeometryCodec** (reiner Bytecodec, kein SQLite):
   GeoPackageBinary mit Magic "GP", Version 0, Byte-Order-/Envelope-
   Flags, SRID, Envelope (XY/XYZ/XYM/XYZM) und WKB; Header strikt
   validiert, malformed → `GeometryError`. Nicht-lineare Typ-Codes
   werden durchgereicht; die `gpkg_extensions`-Registrierung ist
   Backend-Arbeit (Phase 8).

## Interoperabilitätsauswirkung

- Oracle-Differentialtest erweitert: **30/30 Fälle grün** (6
  Geometriefälle); Java läuft mit `--defaultSrsCode` aus der
  `epsg`-Konvention, da Java die Modell-Meta-Attribute nicht für CRS
  nutzt. Einheiten werden für Java als `[INTERLIS.m]` qualifiziert
  (Staging-Transformation im Harness).
- 2.4-Modelle: Java verlangt `WITHOUT OVERLAPS` für SURFACE/AREA/
  MULTI* — der Testkorpus folgt dem (beide Compiler akzeptieren es).

## Testfälle

`test/cases/4xx/*` (6 positive + 1 negativ), WKB-Golden-Vektoren,
verlustfreier Arc-Roundtrip (Kontrollpunkt bleibt exakt erhalten),
Polygon mit Loch, 3D, malformed Blobs, GPKG-Blob-Goldens,
Mapping-Geometrie-Unit-Tests (Storage-Kinds, CRS, Secondary Tables,
Determinismus).
