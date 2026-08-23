#!/bin/bash
# Runs Java ili2pg (baseline ed9e7c20) against the pinned Docker-PostGIS
# instance, creates a schema for one test case and dumps the normalized
# schema + T_ILI2DB_* metadata as JSON.
#
# Usage: run-java-ili2pg.sh <ili2db-dist-dir> <casename> <modelfile> <outjson>
set -euo pipefail

ILI2DB_DIST="${1:?ili2db dist dir required}"
CASE="${2:?case name required}"
MODEL="${3:?model file required}"
OUT="${4:?output json required}"

PORT="${ILI2DB_PG_PORT:-55432}"
DBURL="jdbc:postgresql://localhost:${PORT}/ili2db_test"
DBUSR="ili2db"
DBPWD="ili2db"
SCHEMA="oracle_${CASE}"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"

# 1. PostGIS hochfahren und Healthcheck abwarten.
docker compose -f "${REPO_DIR}/docker/compose.yml" up -d postgis >/dev/null
for _ in $(seq 1 60); do
    if docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        pg_isready -U ili2db -d ili2db_test >/dev/null 2>&1; then
        break
    fi
    sleep 1
done

# 2. Isoliertes Schema pro Fall.
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -c "DROP SCHEMA IF EXISTS ${SCHEMA} CASCADE; CREATE SCHEMA ${SCHEMA};" >/dev/null

# 3. Java ili2pg --schemaimport (smart2, explizite Optionen).
JAVA_HOME="${JAVA_HOME:-}"
JAVA="${JAVA_HOME:+${JAVA_HOME}/bin/java}"
if [ -z "${JAVA_HOME}" ] || [ ! -x "${JAVA}" ]; then
    JAVA="$(command -v java)"
fi
# Main jar with Class-Path manifest (bindist layout: ili2pg-*.jar + libs/).
MAIN_JAR="$(ls "${ILI2DB_DIST}"/ili2pg-*.jar | head -1)"

# ili2db resolves --models <name> as <modeldir>/<name>.ili; our cases use
# model.ili, so stage a copy named after the model.
MODEL_NAME="$(grep -m1 '^MODEL ' "${MODEL}" | awk '{print $2}')"
STAGE_DIR="$(mktemp -d)"
# Java's ili2c resolves units only fully qualified; stage a converted copy.
sed 's/\[m\]/[INTERLIS.m]/g' "${MODEL}" > "${STAGE_DIR}/${MODEL_NAME}.ili"

# Model-side EPSG (!!@ epsg=<code>) is a C++ profile convention; Java
# resolves CRS via its own registry, so pass --defaultSrsCode when the
# model declares one.
EPSG="$(grep -m1 'epsg=' "${MODEL}" | sed 's/.*epsg=//; s/[^0-9].*//' || true)"
SRS_ARGS=""
if [ -n "${EPSG}" ]; then
    SRS_ARGS="--defaultSrsCode ${EPSG}"
fi
"${JAVA}" -jar "${MAIN_JAR}" \
    --dbhost localhost --dbport "${PORT}" --dbdatabase ili2db_test \
    --dbusr "${DBUSR}" --dbpwd "${DBPWD}" \
    --dbschema "${SCHEMA}" \
    --schemaimport \
    --createBasketCol --createGeomIdx --createFk --createFkIdx \
    --smart2Inheritance ${SRS_ARGS} --models "${MODEL_NAME}" \
    --modeldir "${STAGE_DIR}" >/dev/null
rm -rf "${STAGE_DIR}"

# 4. Dump der Struktur + Metadaten.
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -t -A -F $'\t' -c \
    "SELECT table_name FROM information_schema.tables WHERE table_schema='${SCHEMA}' ORDER BY table_name;" > /tmp/oracle_tables.tsv
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -t -A -F $'\t' -c \
    "SELECT table_name, column_name, data_type, is_nullable, ordinal_position
       FROM information_schema.columns WHERE table_schema='${SCHEMA}'
      ORDER BY table_name, ordinal_position;" > /tmp/oracle_columns.tsv
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -t -A -F $'\t' -c \
    "SELECT tablename FROM pg_tables WHERE schemaname='${SCHEMA}' AND tablename LIKE 't_ili2db_%' ORDER BY tablename;" > /tmp/oracle_meta.tsv

# 5. Normalisieren.
python3 "${SCRIPT_DIR}/normalize-schema.py" \
    /tmp/oracle_tables.tsv /tmp/oracle_columns.tsv /tmp/oracle_meta.tsv \
    "${CASE}" "${OUT}"

echo "oracle schema written to ${OUT}"
