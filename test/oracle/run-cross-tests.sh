#!/bin/bash
# Phase 7 Java cross-implementation tests (06-implementation-phases.md §7):
#
#   B. Java create/import -> C++ export -> C++ re-import (semantic check)
#   C. C++ create/import -> Java export (valid XTF, Java reads it back)
#   D. Java create -> C++ import in the Java schema -> C++ export
#
# Skips itself (exit 77) when prerequisites are missing.
set -uo pipefail

ILI2DB_DIST="${1:?ili2db dist dir required}"
BINARY="${2:?ili2pg binary required}"
REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
PORT="${ILI2DB_PG_PORT:-55432}"
JAVA="${JAVA_HOME:+${JAVA_HOME}/bin/java}"
if [ -z "${JAVA_HOME}" ] || [ ! -x "${JAVA}" ]; then
    JAVA="$(command -v java)"
fi

if [ -z "${ILI2DB_DIST}" ] || [ ! -f "${ILI2DB_DIST}/ili2pg-5.5.3-SNAPSHOT.jar" ]; then
    echo "SKIP: Java ili2db bindist not found (${ILI2DB_DIST})"
    exit 77
fi
"${JAVA}" -version 2>&1 | grep -Eq 'version "(1\.8|9|1[0-7])' || {
    echo "SKIP: JDK 8..17 required for the Java oracle"
    exit 77
}
if ! docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        pg_isready -U ili2db -d ili2db_test >/dev/null 2>&1; then
    echo "SKIP: Docker PostGIS not running"
    exit 77
fi

MODEL="${REPO_DIR}/test/oracle/cross/cross.ili"
XTF="${REPO_DIR}/test/oracle/cross/cross.xtf"
MAIN_JAR="$(ls "${ILI2DB_DIST}"/ili2pg-*.jar | head -1)"
FAILURES=0

java_run() {
    "${JAVA}" -jar "${MAIN_JAR}" \
        --dbhost localhost --dbport "${PORT}" \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        "$@"
}

stage_model() {
    STAGE_DIR="$(mktemp -d)"
    sed 's/\[m\]/[INTERLIS.m]/g' "${MODEL}" > "${STAGE_DIR}/Cross.ili"
    echo "${STAGE_DIR}"
}

psql_run() {
    docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        psql -U ili2db -d ili2db_test "$@"
}

drop_schema() { psql_run -q -c "DROP SCHEMA IF EXISTS $1 CASCADE" >/dev/null 2>&1; }

# ---------------------------------------------------------------------------
# B: Java create/import -> C++ export -> C++ re-import
# ---------------------------------------------------------------------------
echo "== B: Java create/import -> C++ export =="
SCHEMA_B="cross_java_b"
drop_schema "${SCHEMA_B}"
psql_run -q -c "CREATE SCHEMA ${SCHEMA_B}" >/dev/null
STAGE="$(stage_model)"
if ! java_run --dbschema "${SCHEMA_B}" --schemaimport \
        --createBasketCol --createGeomIdx --createFk --createFkIdx \
        --smart2Inheritance --models Cross --modeldir "${STAGE}" \
        >/tmp/cross_b_java_schema.log 2>&1; then
    echo "FAIL: Java schemaimport (B)"
    tail -5 /tmp/cross_b_java_schema.log
    FAILURES=1
elif ! java_run --dbschema "${SCHEMA_B}" --import \
        --models Cross --modeldir "${STAGE}" "${XTF}" \
        >/tmp/cross_b_java_import.log 2>&1; then
    echo "FAIL: Java import (B)"
    tail -5 /tmp/cross_b_java_import.log
    FAILURES=1
else
    # C++ export from the Java-created schema (explicit model files: Java
    # does not necessarily store content in the pinned version).
    if ! "${BINARY}" export \
            --model "${MODEL}" \
            --dbhost localhost --dbport "${PORT}" \
            --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
            --dbschema "${SCHEMA_B}" \
            /tmp/cross_b_export.xtf >/tmp/cross_b_cpp_export.log 2>&1; then
        echo "FAIL: C++ export from Java schema (B)"
        tail -5 /tmp/cross_b_cpp_export.log
        FAILURES=1
    else
        cat /tmp/cross_b_cpp_export.log
        # Re-import into a C++ schema and verify rows.
        SCHEMA_B2="cross_cpp_b2"
        drop_schema "${SCHEMA_B2}"
        "${BINARY}" create-schema --model "${MODEL}" \
            --dbhost localhost --dbport "${PORT}" \
            --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
            --dbschema "${SCHEMA_B2}" >/dev/null 2>&1
        if ! "${BINARY}" import --model "${MODEL}" \
                --dbhost localhost --dbport "${PORT}" \
                --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
                --dbschema "${SCHEMA_B2}" --dataset cross-b \
                /tmp/cross_b_export.xtf >/dev/null 2>&1; then
            echo "FAIL: C++ re-import of Java data (B)"
            FAILURES=1
        else
            COUNTS="$(psql_run -t -A -c "SELECT (SELECT count(*) FROM ${SCHEMA_B2}.suba), (SELECT count(*) FROM ${SCHEMA_B2}.subb), (SELECT count(*) FROM ${SCHEMA_B2}.holder), (SELECT count(*) FROM ${SCHEMA_B2}.address), (SELECT count(*) FROM ${SCHEMA_B2}.item);")"
            if [ "${COUNTS}" = "1|1|1|1|1" ]; then
                echo "B PASSED (counts ${COUNTS})"
            else
                echo "FAIL: B counts ${COUNTS}"
                FAILURES=1
            fi
        fi
        drop_schema "${SCHEMA_B2}"
    fi
fi
rm -rf "${STAGE}"
drop_schema "${SCHEMA_B}"

# ---------------------------------------------------------------------------
# C: C++ create/import -> Java export (Java reads the data back)
# ---------------------------------------------------------------------------
echo "== C: C++ create/import -> Java export =="
SCHEMA_C="cross_cpp_c"
drop_schema "${SCHEMA_C}"
"${BINARY}" create-schema --model "${MODEL}" \
    --dbhost localhost --dbport "${PORT}" \
    --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
    --dbschema "${SCHEMA_C}" >/dev/null 2>&1
"${BINARY}" import --model "${MODEL}" \
    --dbhost localhost --dbport "${PORT}" \
    --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
    --dbschema "${SCHEMA_C}" --dataset cross-c "${XTF}" >/dev/null 2>&1
STAGE="$(stage_model)"
if ! java_run --dbschema "${SCHEMA_C}" --export \
        --models Cross --modeldir "${STAGE}" /tmp/cross_c_java_export.xtf \
        >/tmp/cross_c_java_export.log 2>&1; then
    echo "FAIL: Java export from C++ schema (C)"
    tail -5 /tmp/cross_c_java_export.log
    FAILURES=1
else
    echo "C: Java exported $(wc -c < /tmp/cross_c_java_export.xtf) bytes"
    # Java re-imports its own export into a fresh Java schema (roundtrip
    # proof that the C++-created data is readable by Java end to end).
    SCHEMA_C2="cross_java_c2"
    drop_schema "${SCHEMA_C2}"
    psql_run -q -c "CREATE SCHEMA ${SCHEMA_C2}" >/dev/null
    if ! java_run --dbschema "${SCHEMA_C2}" --schemaimport \
            --createBasketCol --createGeomIdx --createFk --createFkIdx \
            --smart2Inheritance --models Cross --modeldir "${STAGE}" \
            >/dev/null 2>&1; then
        echo "FAIL: Java schemaimport (C2)"
        FAILURES=1
    elif ! java_run --dbschema "${SCHEMA_C2}" --import \
            --models Cross --modeldir "${STAGE}" /tmp/cross_c_java_export.xtf \
            >/tmp/cross_c2_java_import.log 2>&1; then
        echo "FAIL: Java re-import of its own export (C)"
        tail -5 /tmp/cross_c2_java_import.log
        FAILURES=1
    else
        echo "C PASSED"
    fi
    drop_schema "${SCHEMA_C2}"
fi
rm -rf "${STAGE}"
drop_schema "${SCHEMA_C}"

# ---------------------------------------------------------------------------
# D: Java create -> C++ import into the Java schema -> C++ export
# ---------------------------------------------------------------------------
echo "== D: Java create -> C++ import -> C++ export =="
SCHEMA_D="cross_java_d"
drop_schema "${SCHEMA_D}"
psql_run -q -c "CREATE SCHEMA ${SCHEMA_D}" >/dev/null
STAGE="$(stage_model)"
if ! java_run --dbschema "${SCHEMA_D}" --schemaimport \
        --createBasketCol --createGeomIdx --createFk --createFkIdx \
        --smart2Inheritance --models Cross --modeldir "${STAGE}" \
        >/dev/null 2>&1; then
    echo "FAIL: Java schemaimport (D)"
    FAILURES=1
elif ! "${BINARY}" import --model "${MODEL}" \
        --dbhost localhost --dbport "${PORT}" \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        --dbschema "${SCHEMA_D}" --dataset cross-d "${XTF}" \
        >/tmp/cross_d_cpp_import.log 2>&1; then
    echo "FAIL: C++ import into Java schema (D)"
    tail -5 /tmp/cross_d_cpp_import.log
    FAILURES=1
elif ! "${BINARY}" export --model "${MODEL}" \
        --dbhost localhost --dbport "${PORT}" \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        --dbschema "${SCHEMA_D}" --dataset cross-d \
        /tmp/cross_d_export.xtf >/dev/null 2>&1; then
    echo "FAIL: C++ export from Java schema (D)"
    FAILURES=1
else
    echo "D PASSED"
fi
rm -rf "${STAGE}"
drop_schema "${SCHEMA_D}"

if [ "${FAILURES}" -ne 0 ]; then
    echo "Java cross-implementation tests FAILED"
    exit 1
fi
echo "Java cross-implementation tests PASSED"
exit 0
