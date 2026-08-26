# Referenz-Baseline der Dependencies

Status: **normativ für Reproduzierbarkeit**  
Stand: 2026-08-26
Phase: 0 (Dependency-Canary)

## 1. Gepinnte Commits

Diese Commits bilden die aktuelle Phase-21-Packaging-Baseline und sind in
`cmake/Ili2dbBaseline.cmake` als Default-Pins hinterlegt. Die ältere Analyse in
`11-source-baseline.md` bleibt als historischer Snapshot erhalten:

| Dependency | Repository | Commit | Branch |
|---|---|---|---|
| ilic-fork | https://github.com/edigonzales/ilic-fork.git | `e901af64247082b5164252b675d87bd7a2aa829d` | `main` |
| iox-cpp | https://github.com/edigonzales/iox-cpp.git | `c82fd5f5a2cd8c1a06eef7b98f492055fb954460` | `codex/vcpkg-binary-pipeline` (vor Merge nach `main`) |

Der ilic-Commit war zum Implementierungsstart der Remote-Head von `main`. Der
iox-Commit stammt aus dem Packaging-Branch und muss vor der Veröffentlichung
in `main` gemergt werden. Die lokalen Checkouts unter `../ilic-fork` und
`../iox-cpp-github` stehen exakt auf diesen Commits.

Versionen (via `project(... VERSION ...)` der Dependencies):

- ilic-fork: `0.10.0` (Runtime-String `0.10.0-SNAPSHOT`, API `ilic::version()`)
- iox-cpp: `0.2.0` (API `iox::version()`)

## 2. Auflösungsmodi

`cmake/Ili2dbDependencies.cmake` löst die Dependencies in dieser Reihenfolge:

1. `ILI2DB_USE_SYSTEM_PACKAGES=ON` → `find_package(ilic CONFIG REQUIRED)` und
   `find_package(iox CONFIG REQUIRED)`. Dieser Modus nutzt die installierten
   vcpkg-Pakete und vermeidet das erneute Kompilieren von iox und ilic.
2. `ILIC_SOURCE_DIR` / `IOX_SOURCE_DIR` (lokale Checkouts, read-only) →
   `add_subdirectory(EXCLUDE_FROM_ALL)`.
3. Sonst kontrollierter FetchContent-Fallback auf den gepinnten Commits.

`ilic-fork` wird dabei **über iox-cpp** bereitgestellt
(`IOX_FETCH_ILIC` + `IOX_ILIC_GIT_TAG` bzw. `IOX_ILIC_SOURCE_DIR`): iox-cpp
bindet ilic selbst als Subprojekt ein; ein zweites direktes
`add_subdirectory` desselben Source-Verzeichnisses wäre ein CMake-Fehler.

Build-Optionen der Dependencies:

- `IOX_ENABLE_ILIC=ON`, `IOX_BUILD_EXAMPLES=OFF`, `IOX_BUILD_TOOLS=OFF`
- `BUILD_TESTING=OFF` während des Einbindens (iox registriert sonst seinen
  kompletten Testbaum auch als eingebettetes Subprojekt; der Wert wird
  danach wiederhergestellt und betrifft die ili2db-cpp-Tests nicht)
- ilic: `ILIC_BUILD_CLI=OFF`, `ILIC_BUILD_TESTS=OFF`,
  `ILIC_ENABLE_NATIVE_REPOSITORY=OFF` (setzt iox-cpp bei der Einbindung)

Transitive Fetches von iox-cpp (expat `R_2_6_4` als Tarball mit SHA256-Pin,
yyjson auf Commit-Pin) sind in iox-cpp selbst gepinnt und werden nicht
dupliziert.

## 3. Consumer und installierbares CMake-Package

`find_package(ili2db CONFIG REQUIRED)` liefert `ili2db::core`,
`ili2db::model`, `ili2db::mapping`, `ili2db::cli-common` (plus Executables).

Das installierte Package referenziert die Dependency-Targets `ilic::core` /
`iox::ilic` **namentlich** und lädt sie über `find_dependency`, sofern sie nicht
bereits als Source-Targets vorhanden sind. Ein Consumer mit vcpkg benötigt
dadurch nur die Registry und:

```cmake
find_package(ili2db CONFIG REQUIRED)
```

Ohne vcpkg bleibt der kontrollierte Source-Consumer-Fallback erhalten (siehe
`test/consumer/CMakeLists.txt`):

```cmake
include(FetchContent)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(IOX_ENABLE_ILIC ON CACHE BOOL "" FORCE)
set(IOX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(IOX_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(IOX_FETCH_ILIC ON CACHE BOOL "" FORCE)
set(IOX_ILIC_GIT_TAG e901af64247082b5164252b675d87bd7a2aa829d CACHE STRING "" FORCE)
FetchContent_Declare(iox
    GIT_REPOSITORY https://github.com/edigonzales/iox-cpp.git
    GIT_TAG c82fd5f5a2cd8c1a06eef7b98f492055fb954460)
FetchContent_MakeAvailable(iox)

find_package(ili2db CONFIG REQUIRED)
```

`ili2db::core` ist frei von externen Abhängigkeiten und kann ohne diese
Bereitstellung konsumiert werden.

## 4. vcpkg-Registry und Binary Cache

`vcpkg.json` erklärt `iox-cpp[ilic]` als Paketabhängigkeit. Die gemeinsame
Registry wird in `vcpkg-configuration.json` einmalig konfiguriert und umfasst
`ilic` und `iox-cpp`; Expat und yyjson kommen aus der gepinnten vcpkg-
Standardregistry. Der eingetragene Registry-Baseline-Commit muss nach der
ersten iox-Publikation auf den von `iox-cpp` ausgegebenen unveränderlichen
Commit aktualisiert werden. Danach benötigen Downstream-Builds keine eigenen
Overlay-Ports mehr.

## 5. Upgrade-Regel

Ein Upgrade von ilic/iox ist ein eigener, bewusster Schritt
(`11-source-baseline.md` §6):

1. Public API gegen `08-class-and-api-specification.md` prüfen.
2. Phase-0-Canaries (`ili2db_ilic_canary`, `ili2db_iox_canary`) auf allen
   drei Plattformen ausführen.
3. Diese Datei aktualisieren.
4. Keine stillen Upgrades während einer Mapping-Phase.
