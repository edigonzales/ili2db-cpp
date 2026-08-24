#!/bin/bash
# Oracle-Differentialtest über alle 3xx-Mappingfälle: Java ili2pg erzeugt
# das Schema in der Docker-PostGIS-Instanz, das Harness normalisiert und
# vergleicht mit dem C++-Plan.
#
# SKIPT (Exit 77) sich selbst, wenn Voraussetzungen fehlen (JDK <= 17,
# Java-ili2db-Bindist, Docker-PostGIS), damit ctest auf Entwicklerrechnern
# ohne Oracle-Infrastruktur grün bleibt.
#
# Usage: run-oracle-tests.sh <ili2db-dist-dir> <cases-dir> <binary>
set -uo pipefail

ILI2DB_DIST="${1:-}"
CASES_DIR="${2:-}"
BINARY="${3:-}"

if [ -z "${ILI2DB_DIST}" ] || [ ! -f "${ILI2DB_DIST}/ili2pg-5.5.3-SNAPSHOT.jar" ]; then
    echo "SKIP: Java ili2db bindist not found (${ILI2DB_DIST})"
    exit 77
fi

# Ein JDK <= 17 wird benötigt (Gradle-5.4.1-Baseline); wir akzeptieren
# JDK 8..17.
JAVA="${JAVA_HOME:+${JAVA_HOME}/bin/java}"
if [ -z "${JAVA_HOME}" ] || [ ! -x "${JAVA}" ]; then
    JAVA="$(command -v java)"
fi
"${JAVA}" -version 2>&1 | grep -Eq 'version "(1\.8|9|1[0-7])' || {
    echo "SKIP: JDK 8..17 required for the Java oracle"
    exit 77
}

if ! docker compose -f "$(dirname "$0")/../../docker/compose.yml" exec -T postgis \
        pg_isready -U ili2db -d ili2db_test >/dev/null 2>&1; then
    echo "SKIP: Docker PostGIS not running"
    exit 77
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
FAILURES=0
COUNT=0
for model in "${CASES_DIR}"/3*/model.ili "${CASES_DIR}"/4*/model.ili; do
    [ -f "${model}" ] || continue
    case_name="$(basename "$(dirname "${model}")")"
    if [ -f "$(dirname "${model}")/expected-error.txt" ]; then
        continue
    fi
    COUNT=$((COUNT + 1))
    "${BINARY}" inspect-mapping --model "${model}" \
        > "/tmp/cpp-${case_name}.json" 2>/dev/null || {
        echo "FAIL ${case_name}: C++ planning failed"
        FAILURES=$((FAILURES + 1))
        continue
    }
    JAVA_HOME="${JAVA_HOME:-}" ILI2DB_PG_PORT="${ILI2DB_PG_PORT:-55433}" \
        "${SCRIPT_DIR}/run-java-ili2pg.sh" "${ILI2DB_DIST}" "${case_name}" \
        "${model}" "/tmp/oracle-${case_name}.json" >/dev/null 2>&1 || {
        echo "FAIL ${case_name}: Java oracle failed"
        FAILURES=$((FAILURES + 1))
        continue
    }
    EXPECTED="${SCRIPT_DIR}/expected-diffs/${case_name}.txt"
    if [ -f "${EXPECTED}" ]; then
        python3 "${SCRIPT_DIR}/compare-schema.py" \
            "/tmp/cpp-${case_name}.json" "/tmp/oracle-${case_name}.json" \
            "${EXPECTED}" || FAILURES=$((FAILURES + 1))
    else
        python3 "${SCRIPT_DIR}/compare-schema.py" \
            "/tmp/cpp-${case_name}.json" "/tmp/oracle-${case_name}.json" \
            || FAILURES=$((FAILURES + 1))
    fi
done

echo "oracle differential tests: ${COUNT} cases, ${FAILURES} failures"

# Phase 5: compare the actually created schema of the local C++ ili2pg
# against the Java-created schema for the mini test case.
"${SCRIPT_DIR}/run-create-schema-oracle.sh" "${ILI2DB_DIST}" \
    "${CASES_DIR}" "${BINARY}" || FAILURES=$((FAILURES + 1))

# Phase 7: Java cross-implementation matrix (B/C/D).
"${SCRIPT_DIR}/run-cross-tests.sh" "${ILI2DB_DIST}" "${BINARY}" \
    || FAILURES=$((FAILURES + 1))

[ "${FAILURES}" -eq 0 ] || exit 1
exit 0
