# ili2db-cpp — C++17 INTERLIS-2 object↔relational mapping stack.
#
# Phase 0 (06-implementation-phases.md): repository, build system and
# dependency canaries. This file intentionally contains no mapping, model or
# database logic; those land in later phases.

cmake_minimum_required(VERSION 3.20)

project(ili2db-cpp VERSION 0.1.0 LANGUAGES CXX)

# Newer CMake versions know which linkers rescan static archives.
if(POLICY CMP0156)
    cmake_policy(SET CMP0156 NEW)
endif()
if(POLICY CMP0179)
    cmake_policy(SET CMP0179 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

set(_ili2db_is_top_level OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(_ili2db_is_top_level ON)
endif()

option(ILI2DB_BUILD_TESTS
    "Build ili2db tests"
    ${_ili2db_is_top_level}
)
option(ILI2DB_BUILD_CLI
    "Build the ili2pg/ili2gpkg/ili2db command line programs"
    ${_ili2db_is_top_level}
)
option(ILI2DB_BUILD_EXAMPLES
    "Build example programs"
    ${_ili2db_is_top_level}
)
option(ILI2DB_ENABLE_INSTALL
    "Generate install rules and CMake package metadata"
    ${_ili2db_is_top_level}
)
# PostgreSQL/PostGIS backend (active since phase 5). Auto-enabled when libpq
# is available; force with -DILI2DB_ENABLE_POSTGRES=ON/OFF. Hints for
# non-standard libpq locations: ILI2DB_POSTGRESQL_ROOT (installation prefix
# with bin/pg_config) or PostgreSQL_EXECUTABLE/PostgreSQL_ROOT directly.
set(ILI2DB_POSTGRESQL_ROOT "" CACHE PATH
    "Root of a PostgreSQL/libpq installation (hint for find_package(PostgreSQL))")
if(NOT ILI2DB_POSTGRESQL_ROOT STREQUAL "" AND NOT DEFINED PostgreSQL_ROOT)
    set(PostgreSQL_ROOT "${ILI2DB_POSTGRESQL_ROOT}")
endif()
if(NOT ILI2DB_POSTGRESQL_ROOT STREQUAL "" AND NOT DEFINED PostgreSQL_EXECUTABLE)
    set(PostgreSQL_EXECUTABLE "${ILI2DB_POSTGRESQL_ROOT}/bin/pg_config")
endif()
if(NOT DEFINED ILI2DB_ENABLE_POSTGRES)
    find_package(PostgreSQL QUIET)
    if(PostgreSQL_FOUND)
        set(ILI2DB_ENABLE_POSTGRES ON)
        set(ILI2DB_ENABLE_POSTGRES ON CACHE BOOL
            "Enable the PostgreSQL/PostGIS backend (auto-detected libpq)"
            FORCE)
    else()
        set(ILI2DB_ENABLE_POSTGRES OFF CACHE BOOL
            "Enable the PostgreSQL/PostGIS backend (libpq not found)"
            FORCE)
    endif()
else()
    if(ILI2DB_ENABLE_POSTGRES AND NOT PostgreSQL_FOUND)
        find_package(PostgreSQL REQUIRED)
    endif()
endif()
option(ILI2DB_ENABLE_GPKG
    "Enable the GeoPackage/SQLite backend"
    ${_ili2db_is_top_level}
)
if(ILI2DB_ENABLE_GPKG AND NOT SQLite3_FOUND)
    find_package(SQLite3 REQUIRED)
endif()
option(ILI2DB_WARNINGS_AS_ERRORS
    "Treat ili2db-cpp warnings as errors"
    OFF
)
unset(_ili2db_is_top_level)

if(ILI2DB_BUILD_TESTS)
    enable_testing()
endif()

set(ILI2DB_GENERATED_DIR "${PROJECT_BINARY_DIR}/generated/ili2db")

include(Ili2dbWarnings)
include(Ili2dbBaseline)
include(Ili2dbDependencies)
include(Ili2dbPackaging)

ili2db_resolve_dependencies()

# ---------------------------------------------------------------------------
# Generated public headers
# ---------------------------------------------------------------------------
set(_ili2db_postgres_num 0)
if(ILI2DB_ENABLE_POSTGRES)
    set(_ili2db_postgres_num 1)
endif()
set(_ili2db_gpkg_num 0)
if(ILI2DB_ENABLE_GPKG)
    set(_ili2db_gpkg_num 1)
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/include/ili2db/core/Version.h.in"
    "${ILI2DB_GENERATED_DIR}/ili2db/core/Version.h"
    @ONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/include/ili2db/core/Config.h.in"
    "${ILI2DB_GENERATED_DIR}/ili2db/core/Config.h"
    @ONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/include/ili2db/core/DependencyInfo.h.in"
    "${ILI2DB_GENERATED_DIR}/ili2db/core/DependencyInfo.h"
    @ONLY
)

# ---------------------------------------------------------------------------
# ili2db-core — version and error infrastructure (STL only)
# ---------------------------------------------------------------------------
add_library(ili2db-core STATIC
    src/core/Version.cpp
    src/core/Error.cpp
    src/core/JsonWriter.cpp
)
add_library(ili2db::core ALIAS ili2db-core)

target_include_directories(ili2db-core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${ILI2DB_GENERATED_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
ili2db_set_warnings(ili2db-core)

# ---------------------------------------------------------------------------
# ili2db-model — ModelView query layer (phase 1).
# Dependency rule (02-architecture.md): model -> core, ilic::core.
# The concrete metamodel headers (metamodel/*.h) are an internal detail:
# the public API exposes only stable IDs and value objects, so the ilic
# source include is PRIVATE and never reaches consumers of the package.
# ---------------------------------------------------------------------------
add_library(ili2db-model STATIC
    src/model/ModelView.cpp
    src/model/ModelInspection.cpp
)
add_library(ili2db::model ALIAS ili2db-model)

target_include_directories(ili2db-model PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
if(NOT ILI2DB_ILIC_SOURCE_DIR STREQUAL "")
    target_include_directories(ili2db-model PRIVATE
        "${ILI2DB_ILIC_SOURCE_DIR}/source")
endif()
# ilic::core is referenced via $<BUILD_INTERFACE> because it is an in-tree
# plain target that cannot be part of our export set. The installed
# ili2dbConfig.cmake resolves and re-attaches the installed dependency target
# (see Ili2dbPackaging.cmake).
target_link_libraries(ili2db-model PUBLIC
    ili2db::core
    "$<BUILD_INTERFACE:ilic::core>"
)
ili2db_set_warnings(ili2db-model)

# ---------------------------------------------------------------------------
# ili2db-mapping — deterministic mapping core (phase 2: flat scalar classes).
# Dependency rule (02-architecture.md): mapping -> core, model.
# MUST NOT link libpq, sqlite3 or XTF readers (checked below).
# ---------------------------------------------------------------------------
add_library(ili2db-mapping STATIC
    src/mapping/BackendCapabilities.cpp
    src/mapping/ClassTablePlanningPass.cpp
    src/mapping/CollectionPlanningPass.cpp
    src/mapping/GeometryPlanningPass.cpp
    src/mapping/MappingCatalog.cpp
    src/mapping/MappingJson.cpp
    src/mapping/MappingPlanner.cpp
    src/mapping/MappingValidationPass.cpp
    src/mapping/MappingValidator.cpp
    src/mapping/MetadataPlanningPass.cpp
    src/mapping/ModelIndexPass.cpp
    src/mapping/Naming.cpp
    src/mapping/PassHelpers.cpp
    src/mapping/PlannerSupport.cpp
    src/mapping/PropertyPath.cpp
    src/mapping/PropertyPlanningPass.cpp
    src/mapping/ReferencePlanningPass.cpp
    src/mapping/RelationalModel.cpp
    src/mapping/StructurePlanningPass.cpp
    src/mapping/Table.cpp
)
add_library(ili2db::mapping ALIAS ili2db-mapping)

target_include_directories(ili2db-mapping PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_include_directories(ili2db-mapping PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/mapping")
target_link_libraries(ili2db-mapping PUBLIC ili2db::model)
ili2db_set_warnings(ili2db-mapping)

# ---------------------------------------------------------------------------
# ili2db-geometry — local WKB<->IOM codecs (phase 4): lossless curved
# geometry, no GEOS, no database access. Depends on iox::core for IomObject.
# ---------------------------------------------------------------------------
add_library(ili2db-iox-core INTERFACE)
add_library(ili2db::iox-core ALIAS ili2db-iox-core)
target_link_libraries(ili2db-iox-core INTERFACE
    "$<BUILD_INTERFACE:iox::core>"
)

add_library(ili2db-geometry STATIC
    src/geometry/IomToWkbConverter.cpp
    src/geometry/WkbToIomDecoder.cpp
)
add_library(ili2db::geometry ALIAS ili2db-geometry)

target_include_directories(ili2db-geometry PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ili2db-geometry PUBLIC
    ili2db::core
)
target_link_libraries(ili2db-geometry PUBLIC ili2db::iox-core)
ili2db_set_warnings(ili2db-geometry)

# ---------------------------------------------------------------------------
# ili2db-gpkg — GeoPackage backend (phase 8): sqlite3 connection, dialect,
# container initialization, catalog writer, geometry binder, id generator.
# The pure byte codec from phase 4 stays free of any database access.
# ---------------------------------------------------------------------------
if(ILI2DB_ENABLE_GPKG)
    add_library(ili2db-gpkg STATIC
        src/gpkg/GeoPackageGeometryCodec.cpp
        src/gpkg/GeoPackageCatalogWriter.cpp
        src/gpkg/GeoPackageDialect.cpp
        src/gpkg/GeoPackageInitializer.cpp
        src/gpkg/GpkgGeometryBinder.cpp
        src/gpkg/GpkgIdGenerator.cpp
        src/gpkg/SqliteConnection.cpp
    )
else()
    add_library(ili2db-gpkg STATIC
        src/gpkg/GeoPackageGeometryCodec.cpp
    )
endif()
add_library(ili2db::gpkg ALIAS ili2db-gpkg)

target_include_directories(ili2db-gpkg PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ili2db-gpkg PUBLIC ili2db::core)
if(ILI2DB_ENABLE_GPKG)
    target_link_libraries(ili2db-gpkg PUBLIC
        ili2db::schema
        ili2db::db
        ili2db::transfer
    )
    target_link_libraries(ili2db-gpkg PRIVATE
        ili2db::metadata
        SQLite::SQLite3
    )
    target_include_directories(ili2db-gpkg PRIVATE ${SQLite3_INCLUDE_DIRS})
endif()
ili2db_set_warnings(ili2db-gpkg)

# ---------------------------------------------------------------------------
# ili2db-schema — physical schema IR and SchemaLowerer (phase 5).
# Dependency rule (02-architecture.md): schema -> core, mapping. No DB
# drivers, no connections.
# ---------------------------------------------------------------------------
add_library(ili2db-schema STATIC
    src/schema/SchemaLowerer.cpp
)
add_library(ili2db::schema ALIAS ili2db-schema)

target_include_directories(ili2db-schema PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ili2db-schema PUBLIC ili2db::mapping)
ili2db_set_warnings(ili2db-schema)

# ---------------------------------------------------------------------------
# ili2db-db — minimal database execution abstraction (phase 5).
# Dependency rule (02-architecture.md): db -> core. No SQL generation, no
# mapping/model knowledge.
# ---------------------------------------------------------------------------
add_library(ili2db-db STATIC
    src/db/DbValue.cpp
)
add_library(ili2db::db ALIAS ili2db-db)

target_include_directories(ili2db-db PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ili2db-db PUBLIC ili2db::core)
ili2db_set_warnings(ili2db-db)

# ---------------------------------------------------------------------------
# ili2db-metadata — T_ILI2DB_* writer/reader (phase 5).
# Dependency rule (02-architecture.md): metadata -> core, mapping, schema,
# db. Backend-specific SQL stays in the backend modules; the repository is
# dialect-parametrized (05-database-backends.md §7).
# ---------------------------------------------------------------------------
add_library(ili2db-metadata STATIC
    src/metadata/MetadataRepository.cpp
)
add_library(ili2db::metadata ALIAS ili2db-metadata)

target_include_directories(ili2db-metadata PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ili2db-metadata PUBLIC
    ili2db::schema
    ili2db::db
)
ili2db_set_warnings(ili2db-metadata)

# ---------------------------------------------------------------------------
# ili2db-transfer — XTF import/export machinery (phase 6).
# Dependency rule (02-architecture.md): transfer -> core, model, mapping, db,
# iox::ilic, iox::geometry. Backend-specific binding (e.g. PostGIS geometry
# functions) stays in the backend modules.
# ---------------------------------------------------------------------------
add_library(ili2db-transfer STATIC
    src/transfer/AssociationRowEncoder.cpp
    src/transfer/ClassReadPlanBuilder.cpp
    src/transfer/CollectionRowEncoder.cpp
    src/transfer/DeferredReferenceQueue.cpp
    src/transfer/EventImporter.cpp
    src/transfer/ExportLookup.cpp
    src/transfer/ExportSession.cpp
    src/transfer/GeometryBridge.cpp
    src/transfer/IdentityMap.cpp
    src/transfer/ImportSession.cpp
    src/transfer/ObjectAssembler.cpp
    src/transfer/ObjectRowEncoder.cpp
    src/transfer/StatementCache.cpp
    src/transfer/StructureRowEncoder.cpp
    src/transfer/ValueCodec.cpp
)
add_library(ili2db::transfer ALIAS ili2db-transfer)

target_include_directories(ili2db-transfer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ili2db-transfer PUBLIC
    ili2db::mapping
    ili2db::db
    ili2db::geometry
)
target_link_libraries(ili2db-transfer PUBLIC ili2db::iox-core)
ili2db_set_warnings(ili2db-transfer)

# ---------------------------------------------------------------------------
# ili2db-postgres — PostgreSQL/PostGIS backend (phase 5): libpq connection,
# dialect, PostGIS check, schema inspector.
# Dependency rule (02-architecture.md): postgres -> core, schema, metadata,
# db, libpq. libpq headers stay private (08-class-and-api-specification
# §K.71).
# ---------------------------------------------------------------------------
if(ILI2DB_ENABLE_POSTGRES)
    add_library(ili2db-postgres STATIC
        src/postgres/PgConnection.cpp
        src/postgres/PgIdGenerator.cpp
        src/postgres/PostgresDialect.cpp
        src/postgres/PostgisGeometryBinder.cpp
        src/postgres/PostgisSupport.cpp
        src/postgres/PgSchemaInspector.cpp
    )
    add_library(ili2db::postgres ALIAS ili2db-postgres)

    target_include_directories(ili2db-postgres PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )
    target_link_libraries(ili2db-postgres PUBLIC
        ili2db::schema
        ili2db::db
        ili2db::transfer
    )
    target_link_libraries(ili2db-postgres PRIVATE
        PostgreSQL::PostgreSQL
    )
    ili2db_set_warnings(ili2db-postgres)
endif()

# ---------------------------------------------------------------------------
# ili2db-cli-common — shared CLI controller (version/doctor in phase 0)
# ---------------------------------------------------------------------------
if(ILI2DB_BUILD_CLI)
    add_library(ili2db-cli-common STATIC
        src/cli/CliApplication.cpp
    )
    add_library(ili2db::cli-common ALIAS ili2db-cli-common)

    target_include_directories(ili2db-cli-common PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${ILI2DB_GENERATED_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )
    target_link_libraries(ili2db-cli-common PUBLIC ili2db::core)
    target_link_libraries(ili2db-cli-common PRIVATE
        ili2db::model
        ili2db::mapping)
    if(ILI2DB_ENABLE_POSTGRES)
        target_link_libraries(ili2db-cli-common PRIVATE
            ili2db::schema
            ili2db::postgres
            ili2db::metadata
            ili2db::transfer
            iox::ilic
            iox::xtf)
    endif()
    if(ILI2DB_ENABLE_GPKG)
        target_link_libraries(ili2db-cli-common PRIVATE
            ili2db::schema
            ili2db::gpkg
            ili2db::metadata
            ili2db::transfer
            iox::ilic
            iox::xtf)
    endif()
    ili2db_set_warnings(ili2db-cli-common)

    # Native user-facing frontends. They are thin mains over CliApplication
    # and must never contain mapping or backend logic of their own.
    add_executable(ili2pg src/cli/ili2pg_main.cpp)
    target_link_libraries(ili2pg PRIVATE ili2db::cli-common)
    ili2db_set_warnings(ili2pg)

    add_executable(ili2gpkg src/cli/ili2gpkg_main.cpp)
    target_link_libraries(ili2gpkg PRIVATE ili2db::cli-common)
    ili2db_set_warnings(ili2gpkg)

    # Optional unified developer frontend (MAY per 02-architecture.md §12).
    add_executable(ili2db src/cli/ili2db_main.cpp)
    target_link_libraries(ili2db PRIVATE ili2db::cli-common)
    ili2db_set_warnings(ili2db)
endif()

# ---------------------------------------------------------------------------
# Architecture guard: module dependency rules (02-architecture.md §3)
# ---------------------------------------------------------------------------
ili2db_check_module_dependencies()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ILI2DB_BUILD_TESTS)
    add_subdirectory(test)
endif()

# ---------------------------------------------------------------------------
# Examples
# ---------------------------------------------------------------------------
if(ILI2DB_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# ---------------------------------------------------------------------------
# Install rules and CMake package metadata
# ---------------------------------------------------------------------------
if(ILI2DB_ENABLE_INSTALL)
    ili2db_configure_packaging()
endif()
