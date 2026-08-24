#!/bin/bash
# Phase 5 PostgreSQL integration tests (12-local-cli-and-docker-development.md
# §4/§5.2): the C++ test binary and the local ili2pg executable run on the
# HOST and connect to the pinned Docker-PostGIS instance over TCP.
#
# Usage: run-pg-integration.sh <test-binary> <ili2pg-binary>
#
# Skips itself (exit 77) when the Docker-PostGIS instance is not reachable so
# that developer machines without Docker stay green
# (12-local-cli-and-docker-development.md §5.2).
set -uo pipefail

TEST_BINARY="${1:?test binary required}"
ILI2PG_BINARY="${2:?ili2pg binary required}"

REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
PORT="${ILI2DB_PG_PORT:-55432}"

# 1. Database must be reachable; otherwise skip (ctest SKIP_RETURN_CODE).
if ! docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        pg_isready -U ili2db -d ili2db_test >/dev/null 2>&1; then
    echo "SKIP: Docker PostGIS not running (start with: docker compose -f docker/compose.yml up -d postgis)"
    exit 77
fi

FAILURES=0

# 2. API-level integration test: create schema, introspect, metadata
#    read-back, error case.
echo "== pg_create_schema_test =="
if ! "${TEST_BINARY}"; then
    echo "FAIL: pg_create_schema_test"
    FAILURES=1
fi

# 3. CLI happy path (12-local-cli-and-docker-development.md §4):
#    ili2pg create-schema against the same database.
echo "== ili2pg create-schema (CLI) =="
CLI_SCHEMA="ili2db_cli_${PORT}"
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -q \
    -c "DROP SCHEMA IF EXISTS ${CLI_SCHEMA} CASCADE" >/dev/null 2>&1

if ! "${ILI2PG_BINARY}" create-schema \
        --model "${REPO_DIR}/test/cases/300_inheritance_abstract_base/model.ili" \
        --dbhost localhost --dbport "${PORT}" \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        --dbschema "${CLI_SCHEMA}" >/tmp/ili2db_cli_create.out 2>/tmp/ili2db_cli_create.err; then
    echo "FAIL: ili2pg create-schema returned non-zero"
    cat /tmp/ili2db_cli_create.err
    FAILURES=1
else
    cat /tmp/ili2db_cli_create.out
fi

# The CLI-created schema must actually exist and contain the metadata.
TABLE_COUNT="$(docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -t -A \
    -c "SELECT count(*) FROM information_schema.tables WHERE table_schema='${CLI_SCHEMA}';")"
if [ "${TABLE_COUNT}" != "12" ]; then
    echo "FAIL: expected 12 tables in ${CLI_SCHEMA}, found ${TABLE_COUNT}"
    FAILURES=1
else
    echo "CLI schema ${CLI_SCHEMA}: 12 tables"
fi

# 4. CLI error case: unreachable port must fail with a clear diagnostic and
#    exit code 1 (never hang or dump).
if "${ILI2PG_BINARY}" create-schema \
        --model "${REPO_DIR}/test/cases/100_scalar_basics/model.ili" \
        --dbhost localhost --dbport 1 \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        --dbschema should_not_exist >/dev/null 2>/tmp/ili2db_cli_bad.err; then
    echo "FAIL: create-schema against unreachable port succeeded"
    FAILURES=1
elif ! grep -q "cannot connect" /tmp/ili2db_cli_bad.err; then
    echo "FAIL: unexpected error for unreachable port:"
    cat /tmp/ili2db_cli_bad.err
    FAILURES=1
else
    echo "unreachable port rejected with clear error"
fi

# Cleanup of the CLI schema.
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -q \
    -c "DROP SCHEMA IF EXISTS ${CLI_SCHEMA} CASCADE" >/dev/null 2>&1

if [ "${FAILURES}" -ne 0 ]; then
    echo "postgres integration tests FAILED"
    exit 1
fi
echo "postgres integration tests PASSED"
exit 0
