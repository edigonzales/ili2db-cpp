#!/bin/bash
# Phase 5 Java-oracle test (07 §8, 06-implementation-phases.md phase 5):
# Java ili2pg creates a schema for the mini test case, C++ ili2pg creates
# one too; both are dumped, normalized and compared.
#
# Usage: run-create-schema-oracle.sh <ili2db-dist-dir> <cases-dir> <ili2pg-binary>
#
# Skips itself (exit 77) when prerequisites are missing.
set -euo pipefail

ILI2DB_DIST="${1:-}"
CASES_DIR="${2:-}"
BINARY="${3:-}"
CASE="300_inheritance_abstract_base"

if [ -z "${ILI2DB_DIST}" ] || [ ! -f "${ILI2DB_DIST}/ili2pg-5.5.3-SNAPSHOT.jar" ]; then
    echo "SKIP: Java ili2db bindist not found (${ILI2DB_DIST})"
    exit 77
fi

JAVA="${JAVA_HOME:+${JAVA_HOME}/bin/java}"
if [ -z "${JAVA_HOME}" ] || [ ! -x "${JAVA}" ]; then
    JAVA="$(command -v java)"
fi
"${JAVA}" -version 2>&1 | grep -Eq 'version "(1\.8|9|1[0-7])' || {
    echo "SKIP: JDK 8..17 required for the Java oracle"
    exit 77
}

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
PORT="${ILI2DB_PG_PORT:-55432}"

if ! docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        pg_isready -U ili2db -d ili2db_test >/dev/null 2>&1; then
    echo "SKIP: Docker PostGIS not running"
    exit 77
fi

MODEL="${CASES_DIR}/${CASE}/model.ili"
WORK="$(mktemp -d)"

# 1. Java creates the schema and dumps the normalized description.
"${SCRIPT_DIR}/run-java-ili2pg.sh" "${ILI2DB_DIST}" "${CASE}" \
    "${MODEL}" "${WORK}/oracle-schema.json" >/dev/null

# 2. C++ creates the schema for the same case in a separate schema.
CPP_SCHEMA="cpp_${CASE}_${PORT}"
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -q \
    -c "DROP SCHEMA IF EXISTS ${CPP_SCHEMA} CASCADE" >/dev/null
"${BINARY}" create-schema \
    --model "${MODEL}" \
    --dbhost localhost --dbport "${PORT}" \
    --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
    --dbschema "${CPP_SCHEMA}" >/dev/null

# 3. Dump the C++-created schema and normalize it.
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -t -A -F $'\t' -c \
    "SELECT table_name FROM information_schema.tables WHERE table_schema='${CPP_SCHEMA}' ORDER BY table_name;" > "${WORK}/cpp_tables.tsv"
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -t -A -F $'\t' -c \
    "SELECT table_name, column_name, data_type, is_nullable, ordinal_position
       FROM information_schema.columns WHERE table_schema='${CPP_SCHEMA}'
      ORDER BY table_name, ordinal_position;" > "${WORK}/cpp_columns.tsv"
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -t -A -F $'\t' -c \
    "SELECT tablename FROM pg_tables WHERE schemaname='${CPP_SCHEMA}' AND tablename LIKE 't_ili2db_%' ORDER BY tablename;" > "${WORK}/cpp_meta.tsv"
python3 "${SCRIPT_DIR}/normalize-schema.py" \
    "${WORK}/cpp_tables.tsv" "${WORK}/cpp_columns.tsv" "${WORK}/cpp_meta.tsv" \
    "${CASE}" "${WORK}/cpp-schema.json"

# 4. Compare the two created schemas.
python3 "${SCRIPT_DIR}/compare-created-schema.py" \
    "${WORK}/cpp-schema.json" "${WORK}/oracle-schema.json"

# Cleanup.
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -q \
    -c "DROP SCHEMA IF EXISTS ${CPP_SCHEMA} CASCADE" >/dev/null 2>&1
rm -rf "${WORK}"

echo "create-schema oracle comparison for ${CASE} passed"
