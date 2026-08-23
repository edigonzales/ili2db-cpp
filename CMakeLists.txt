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
option(ILI2DB_ENABLE_POSTGRES
    "Enable the PostgreSQL/PostGIS backend (implementation planned for phase 5)"
    OFF
)
option(ILI2DB_ENABLE_GPKG
    "Enable the GeoPackage/SQLite backend (implementation planned for phase 8)"
    OFF
)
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
# ili2dbConfig.cmake re-attaches the reference for consumers, who provision
# ilic::core themselves (see Ili2dbPackaging.cmake).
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
    iox::core
)
ili2db_set_warnings(ili2db-geometry)

# ---------------------------------------------------------------------------
# ili2db-gpkg — GeoPackageBinary codec (phase 4): pure byte codec, no
# SQLite/database access; the gpkg backend itself follows in phase 8.
# ---------------------------------------------------------------------------
add_library(ili2db-gpkg STATIC
    src/gpkg/GeoPackageGeometryCodec.cpp
)
add_library(ili2db::gpkg ALIAS ili2db-gpkg)

target_include_directories(ili2db-gpkg PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ili2db-gpkg PUBLIC ili2db::core)
ili2db_set_warnings(ili2db-gpkg)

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
