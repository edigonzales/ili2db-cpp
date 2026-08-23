# 11 – Analysierte Quellen und Baseline

Stand der Analyse: 2026-08-23.

## 1. Java ili2db

Repository:

- `https://github.com/claeis/ili2db`
- Branch: `master`
- analysierter HEAD: `ed9e7c20c9148b02d42e1846e2c5c555341aa257`
- Commit message: `start 5.5.3`

Wichtige Pfade:

```text
src/ch/ehi/ili2db/mapping/Viewable2TableMapper.java
src/ch/ehi/ili2db/mapping/ViewableWrapper.java
src/ch/ehi/ili2db/mapping/StructAttrPath.java
src/ch/ehi/ili2db/mapping/NameMapping.java
src/ch/ehi/ili2db/fromili/TransferFromIli.java
src/ch/ehi/ili2db/fromili/FromIliRecordConverter.java
src/ch/ehi/ili2db/converter/AbstractRecordConverter.java
src/ch/ehi/ili2db/fromxtf/TransferFromXtf.java
src/ch/ehi/ili2db/fromxtf/FromXtfRecordConverter.java
src/ch/ehi/ili2db/toxtf/TransferToXtf.java
src/ch/ehi/ili2db/toxtf/ToXtfRecordConverter.java
src/ch/ehi/ili2db/base/DbNames.java
ili2gpkg/src/ch/ehi/ili2gpkg/GpkgMapping.java
ili2gpkg/src/ch/ehi/ili2gpkg/GpkgColumnConverter.java
```

Die grosse Java-Testdatenbasis wurde als Feature-Inventar betrachtet, wird aber nicht als zu kopierender Testkorpus verwendet.

## 2. ehisqlgen

Repository:

- `https://github.com/claeis/ehisqlgen`

Analysiert insbesondere:

```text
src/ch/ehi/sqlgen/repository/DbSchema.java
src/ch/ehi/sqlgen/repository/DbTable.java
src/ch/ehi/sqlgen/repository/DbColumn*.java
src/ch/ehi/sqlgen/generator_impl/jdbc/GeneratorPostgresql.java
```

Schlussfolgerung: kleines eigenes Schema-IR genügt; kein Port nötig.

## 3. ilic-fork

Repository:

- `https://github.com/edigonzales/ilic-fork`
- Baseline branch: `main`
- beobachteter HEAD: `9dab599e98027208b5e168dcaaa8bd56906a67c2`
- Projektversion: 0.10.x / 0.10.0-SNAPSHOT Familie.

Wichtige öffentliche/semipublic Pfade:

```text
include/ilic/ModelCompilation.h
include/ilic/Compiler.h
source/metamodel/MetaModel.h
source/metamodel/MetaModelStore.*
packages/compiler-wasm/*
```

Wichtiger Vertrag:

- `ilic::ModelCompilation`
- `ModelCompilationInput`
- `ModelSource`
- `MetaModelStore`
- bestehendes IlisMeta-artiges Metamodell.

## 4. iox-cpp

Repository/Mirror:

- `https://github.com/edigonzales/iox-cpp`

Wichtig: Der GitHub-Mirror zeigte zum Analysezeitpunkt `codex-port` als Default Branch, aber die für moderne Consumer relevante Paket-/SDK-Linie liegt auf **`main`**.

Baseline für ili2db-cpp:

- Branch: `main`
- beobachteter `main` HEAD: `b06042be57a823dfb4af9735fbe6f692ea00ab81`
- paketierte 0.2.0-Kompatibilitätsbasis/Commit: `600d191e387405b3e957617f7a1e6dd7a29a1d94`

Wichtige API:

```text
include/iox/ilic/IlicModelIndex.h
include/iox/geometry/GeometryDescriptor.h
include/iox/geometry/IomGeometryConverter.h
include/iox/Events.h
include/iox/IomObject.h
include/iox/IomValue.h
include/iox/Reader.h
include/iox/Writer.h
```

Benötigte CMake Targets:

```text
iox::core
iox::geometry
iox::xtf
iox::ilic
```

## 5. Downstream-Referenzen

### duckdb-interlis

Repository:

- `https://github.com/edigonzales/duckdb-interlis`

Die aktuelle CMake-Konfiguration pinnt konkrete ilic-/iox-Commits und benutzt native APIs direkt. Relevante Verträge:

```text
ilic::core
iox::ilic
ilic::ModelCompilation
metamodel::MetaModelStore
iox::ilic::IlicModelIndex
IlicXtfReader
IomObject / IomValue / IoxEvent
IomGeometryConverter
```

Downstream darf nicht für ili2db-cpp angepasst werden.

### interlis-language-tools

Repository:

- `https://github.com/edigonzales/interlis-language-tools`

Die Language-Service-Schicht konsumiert `@ilic/compiler-wasm` 0.10.0 und die bestehende Session-/WASM-API. Diese Schnittstelle wird durch ili2db-cpp nicht verändert.

## 6. Reproduzierbarkeit

Vor Beginn der Implementierung SHOULD das neue Repository in `docs/reference-baseline.md` die tatsächlich gepinnten dependency commits festhalten.

Wenn sich ilic/iox zwischen Spezifikation und Implementierungsstart weiterentwickeln:

1. Public API gegen diese Spezifikation prüfen.
2. Dependency Canaries aus Phase 0 ausführen.
3. Source baseline im neuen Repo aktualisieren.
4. keine stillen Upgrades während einer Mappingphase.
