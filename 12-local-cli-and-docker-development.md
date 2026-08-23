# Lokale CLI-Ausführung und Docker-PostGIS

Status: **normativ**

## 1. Grundsatz

`ili2pg` ist ein natives Programm. Der normale Entwicklungs- und Benutzertestfall lautet:

```text
macOS/Linux/Windows Host
  ├─ ./ili2pg ...
  ├─ ctest / Integration-Test-Harness
  └─ Java ili2pg Oracle (nur Conformance-Tests)
          │
          │ TCP localhost:<published-port>
          ▼
Docker / Docker-compatible Runtime
  └─ PostgreSQL + PostGIS
```

Docker ist **nicht** die Laufzeitverpackung von `ili2pg`. Docker stellt im Projekt die reproduzierbare PostgreSQL/PostGIS-Infrastruktur bereit.

## 2. User-facing Executables

MUST:

- `ili2pg` als natives Executable installieren können.
- `ili2pg --help`, `ili2pg version`, `ili2pg doctor` ohne Docker ausführen können.
- `ili2pg create-schema`, `ili2pg import`, `ili2pg export` gegen jede normal erreichbare kompatible PostgreSQL/PostGIS-Instanz ausführen können.
- Host/Port/Database/User/Password/SSL sauber konfigurierbar machen.
- Passwort aus Environment/Secret-Mechanismus lesen können.

`ili2gpkg` ist analog ein natives Executable; dafür ist keine Docker-Laufzeit nötig.

Ein zusätzliches `ili2db` Unified-Frontend MAY existieren, ist aber nicht die einzige CLI.

## 3. Repository-Docker-Setup

Ab Phase 5 MUST das Repository eine Compose-Datei enthalten, z.B.:

```text
docker/compose.yml
docker/.env.example
```

Die konkrete PostgreSQL-/PostGIS-Version wird beim Repository-Setup **fest gepinnt**; kein `latest`-Tag. Für Release-/CI-Reproduzierbarkeit SHOULD zusätzlich der Image-Digest fixiert oder regelmässig kontrolliert aktualisiert werden.

Konzeptuelles Compose-Beispiel:

```yaml
services:
  postgis:
    image: postgis/postgis:<pinned-postgres-postgis-tag>
    environment:
      POSTGRES_DB: ili2db_test
      POSTGRES_USER: ili2db
      POSTGRES_PASSWORD: ili2db
    ports:
      - "${ILI2DB_PG_PORT:-55432}:5432"
    healthcheck:
      test: ["CMD-SHELL", "pg_isready -U ili2db -d ili2db_test"]
      interval: 2s
      timeout: 3s
      retries: 30
```

Keine produktiven Credentials in der Compose-Datei. Die oben gezeigten Werte sind ausschliesslich lokale Testwerte.

## 4. Lokaler Entwicklungsablauf

Normativer Happy Path:

```bash
docker compose -f docker/compose.yml up -d postgis
cmake --build build --target ili2pg
./build/.../ili2pg doctor --dbhost localhost --dbport 55432 ...
./build/.../ili2pg create-schema ...
./build/.../ili2pg import ... data.xtf
./build/.../ili2pg export ... out.xtf
```

Das Repository SHOULD Wrapper-Skripte oder CMake-Presets bereitstellen, damit Port und Test-Credentials nicht an mehreren Stellen dupliziert werden.

## 5. Testklassen

### 5.1 Unit-Tests

Kein Docker:

- `ModelView`
- `MappingPlanner`
- Naming
- RelationalModel-Invarianten
- Schema-IR
- lineare und curved Geometry-Codecs
- GeoPackageBinary Codec
- Metadata-Serialisierung soweit rein

### 5.2 PostgreSQL-Integrationstests

Docker-PostGIS ist Pflicht:

- DDL anwenden
- Schema introspektieren
- `T_ILI2DB_*` schreiben/lesen
- Import
- Export
- Referenzen/Forward References
- Geometry inklusive `CIRCULARSTRING`, `COMPOUNDCURVE`, `CURVEPOLYGON`
- Transaktionen und Rollback

Das getestete C++-Programm bzw. die Test-Binary läuft **lokal auf dem Host**.

### 5.3 Java-Oracle-/Conformance-Tests

- Java `ili2pg` wird als lokaler externer Prozess gestartet.
- C++ `ili2pg` wird als lokaler externer Prozess oder direkt über Test-API gestartet.
- Beide verbinden sich auf eine gepinnte Docker-PostGIS-Version.
- Pro Richtung werden getrennte DBs/Schemata verwendet, damit kein Test unabsichtlich Artefakte des anderen wiederverwendet.
- Oracle-Version/Commit und Java-Artefakt werden gepinnt.

## 6. CI

Ab Phase 5 auf Linux pro PR:

1. Repository auschecken.
2. Docker-PostGIS starten.
3. Healthcheck abwarten.
4. C++ lokal bauen.
5. Unit-Tests lokal ausführen.
6. PostgreSQL-Integrationstests lokal gegen den Container ausführen.
7. Java-Oracle-Tests lokal gegen den Container ausführen.
8. Logs bei Fehlern sichern.
9. Compose-Stack zuverlässig abbauen.

macOS/Windows müssen mindestens native Build-/Unit-/CLI-Canaries erfüllen. Docker-Integration SHOULD dort ebenfalls vorhanden sein, wenn Runner und Docker-Runtime zuverlässig verfügbar sind.

## 7. Kreisbögen

Die Docker-PostGIS-Testmatrix MUST einen echten INTERLIS-Arc enthalten und nachweisen:

```text
XTF Arc
  → iox-cpp Arc-Segment
  → native PostGIS Curve
  → DB read
  → iox-cpp Arc-Segment
  → XTF Arc
```

Der Standardtest darf keine Segmentierung/Toleranznormalisierung verwenden. Ein späterer `Stroke`-Kompatibilitätsmodus bekommt separate Tests und darf den nativen Curve-Pfad nicht ersetzen.
