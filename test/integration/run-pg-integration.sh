#!/bin/bash
# Phase 5/6 PostgreSQL integration tests (12-local-cli-and-docker-development.md
# §4/§5.2): the C++ test binaries and the local ili2pg executable run on the
# HOST and connect to the pinned Docker-PostGIS instance over TCP.
#
# Usage: run-pg-integration.sh <create-schema-test> <import-test> <roundtrip-test> <ili2pg-binary>
#
# Skips itself (exit 77) when the Docker-PostGIS instance is not reachable so
# that developer machines without Docker stay green
# (12-local-cli-and-docker-development.md §5.2).
set -uo pipefail

CREATE_TEST="${1:?create-schema test binary required}"
IMPORT_TEST="${2:?import test binary required}"
ROUNDTRIP_TEST="${3:?roundtrip test binary required}"
ILI2PG_BINARY="${4:?ili2pg binary required}"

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
if ! "${CREATE_TEST}"; then
    echo "FAIL: pg_create_schema_test"
    FAILURES=1
fi

# 3. API-level import test: create schema, import XTF, verify rows,
#    rollback on error.
echo "== pg_import_test =="
if ! "${IMPORT_TEST}"; then
    echo "FAIL: pg_import_test"
    FAILURES=1
fi

# 4. API-level roundtrip test (phase 7): create + import + export +
#    re-import with semantic equality of both database states.
echo "== pg_roundtrip_test =="
if ! "${ROUNDTRIP_TEST}"; then
    echo "FAIL: pg_roundtrip_test"
    FAILURES=1
fi

# 5. CLI happy path (12-local-cli-and-docker-development.md §4):
#    ili2pg create-schema + ili2pg import against the same database.
echo "== ili2pg create-schema + import (CLI) =="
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

# CLI import smoke: 200_flat_scalars has a matching minimal XTF fixture.
if [ -f "${REPO_DIR}/test/cases/200_flat_scalars/data.xtf" ]; then
    CLI_IMP_SCHEMA="ili2db_cli_imp_${PORT}"
    docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        psql -U ili2db -d ili2db_test -q \
        -c "DROP SCHEMA IF EXISTS ${CLI_IMP_SCHEMA} CASCADE" >/dev/null 2>&1
    "${ILI2PG_BINARY}" create-schema \
        --model "${REPO_DIR}/test/cases/200_flat_scalars/model.ili" \
        --dbhost localhost --dbport "${PORT}" \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        --dbschema "${CLI_IMP_SCHEMA}" >/dev/null 2>&1
    if ! "${ILI2PG_BINARY}" import \
            --model "${REPO_DIR}/test/cases/200_flat_scalars/model.ili" \
            --dbhost localhost --dbport "${PORT}" \
            --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
            --dbschema "${CLI_IMP_SCHEMA}" \
            --dataset cli-dataset \
            "${REPO_DIR}/test/cases/200_flat_scalars/data.xtf" \
            >/tmp/ili2db_cli_import.out 2>/tmp/ili2db_cli_import.err; then
        echo "FAIL: ili2pg import returned non-zero"
        cat /tmp/ili2db_cli_import.err
        FAILURES=1
    else
        cat /tmp/ili2db_cli_import.out
        ROW_COUNT="$(docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
            psql -U ili2db -d ili2db_test -t -A \
            -c "SELECT count(*) FROM ${CLI_IMP_SCHEMA}.sample;")"
        if [ "${ROW_COUNT}" != "2" ]; then
            echo "FAIL: expected 2 imported rows, found ${ROW_COUNT}"
            FAILURES=1
        else
            echo "CLI import ${CLI_IMP_SCHEMA}: 2 rows"
        fi
    fi
    docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        psql -U ili2db -d ili2db_test -q \
        -c "DROP SCHEMA IF EXISTS ${CLI_IMP_SCHEMA} CASCADE" >/dev/null 2>&1
fi

# 6. CLI export smoke: export the CLI-imported dataset without --model
#    (stored model content) and re-import it into a fresh schema.
if [ -f "${REPO_DIR}/test/cases/200_flat_scalars/data.xtf" ]; then
    CLI_EXP_SCHEMA="ili2db_cli_exp_${PORT}"
    docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        psql -U ili2db -d ili2db_test -q \
        -c "DROP SCHEMA IF EXISTS ${CLI_EXP_SCHEMA} CASCADE" >/dev/null 2>&1
    "${ILI2PG_BINARY}" create-schema \
        --model "${REPO_DIR}/test/cases/200_flat_scalars/model.ili" \
        --dbhost localhost --dbport "${PORT}" \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        --dbschema "${CLI_EXP_SCHEMA}" >/dev/null 2>&1
    "${ILI2PG_BINARY}" import \
        --model "${REPO_DIR}/test/cases/200_flat_scalars/model.ili" \
        --dbhost localhost --dbport "${PORT}" \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        --dbschema "${CLI_EXP_SCHEMA}" \
        --dataset cli-export-dataset \
        "${REPO_DIR}/test/cases/200_flat_scalars/data.xtf" >/dev/null 2>&1
    if ! "${ILI2PG_BINARY}" export \
            --dbhost localhost --dbport "${PORT}" \
            --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
            --dbschema "${CLI_EXP_SCHEMA}" \
            --dataset cli-export-dataset \
            /tmp/ili2db_cli_export.xtf \
            >/tmp/ili2db_cli_export.out 2>/tmp/ili2db_cli_export.err; then
        echo "FAIL: ili2pg export returned non-zero"
        cat /tmp/ili2db_cli_export.err
        FAILURES=1
    else
        cat /tmp/ili2db_cli_export.out
        # Re-import the exported file into a second schema.
        CLI_RE_SCHEMA="ili2db_cli_re_${PORT}"
        docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
            psql -U ili2db -d ili2db_test -q \
            -c "DROP SCHEMA IF EXISTS ${CLI_RE_SCHEMA} CASCADE" >/dev/null 2>&1
        "${ILI2PG_BINARY}" create-schema \
            --model "${REPO_DIR}/test/cases/200_flat_scalars/model.ili" \
            --dbhost localhost --dbport "${PORT}" \
            --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
            --dbschema "${CLI_RE_SCHEMA}" >/dev/null 2>&1
        if ! "${ILI2PG_BINARY}" import \
                --model "${REPO_DIR}/test/cases/200_flat_scalars/model.ili" \
                --dbhost localhost --dbport "${PORT}" \
                --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
                --dbschema "${CLI_RE_SCHEMA}" \
                --dataset cli-reexport-dataset \
                /tmp/ili2db_cli_export.xtf >/dev/null 2>&1; then
            echo "FAIL: re-import of CLI export returned non-zero"
            FAILURES=1
        else
            RE_COUNT="$(docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
                psql -U ili2db -d ili2db_test -t -A \
                -c "SELECT count(*) FROM ${CLI_RE_SCHEMA}.sample;")"
            if [ "${RE_COUNT}" != "2" ]; then
                echo "FAIL: expected 2 re-imported rows, found ${RE_COUNT}"
                FAILURES=1
            else
                echo "CLI export roundtrip ${CLI_RE_SCHEMA}: 2 rows"
            fi
        fi
        docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
            psql -U ili2db -d ili2db_test -q \
            -c "DROP SCHEMA IF EXISTS ${CLI_RE_SCHEMA} CASCADE" >/dev/null 2>&1
    fi
    docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        psql -U ili2db -d ili2db_test -q \
        -c "DROP SCHEMA IF EXISTS ${CLI_EXP_SCHEMA} CASCADE" >/dev/null 2>&1
    rm -f /tmp/ili2db_cli_export.xtf
fi

# 7. CLI error case: unreachable port must fail with a clear diagnostic and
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

# 8. Streaming: a larger transfer (20000 objects) imports via the chunked
#    CLI feed; the identity map is the only O(n) structure (controlled
#    memory growth, 04 §11/§27; no strict RSS assertion on the host).
echo "== ili2pg import streaming (20000 objects) =="
STREAM_SCHEMA="ili2db_stream_${PORT}"
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -q \
    -c "DROP SCHEMA IF EXISTS ${STREAM_SCHEMA} CASCADE" >/dev/null 2>&1
"${ILI2PG_BINARY}" create-schema \
    --model "${REPO_DIR}/test/cases/200_flat_scalars/model.ili" \
    --dbhost localhost --dbport "${PORT}" \
    --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
    --dbschema "${STREAM_SCHEMA}" >/dev/null 2>&1
python3 - "${REPO_DIR}/test/cases/200_flat_scalars/data.xtf" /tmp/ili2db_stream.xtf <<'PYEOF'
import sys

head, tail = [], []
with open(sys.argv[1], encoding="utf-8") as handle:
    lines = handle.read().splitlines()
marker = None
closer = None
for i, line in enumerate(lines):
    if "BID=" in line:
        marker = i
    if line.startswith("</FlatScalars.Objects>"):
        closer = i
head = lines[: marker + 1]
tail = lines[closer:]
with open(sys.argv[2], "w", encoding="utf-8") as out:
    out.write("\n".join(head) + "\n")
    for i in range(20000):
        out.write(
            '<FlatScalars.Objects.Sample TID="s%06d">'
            "<boolAttr>true</boolAttr>"
            "<mandatoryText>row-%d</mandatoryText>"
            "</FlatScalars.Objects.Sample>\n" % (i, i)
        )
    out.write("\n".join(tail) + "\n")
PYEOF
if ! "${ILI2PG_BINARY}" import \
        --model "${REPO_DIR}/test/cases/200_flat_scalars/model.ili" \
        --dbhost localhost --dbport "${PORT}" \
        --dbdatabase ili2db_test --dbusr ili2db --dbpwd ili2db \
        --dbschema "${STREAM_SCHEMA}" \
        --dataset stream-dataset \
        /tmp/ili2db_stream.xtf >/tmp/ili2db_stream.out 2>/tmp/ili2db_stream.err; then
    echo "FAIL: streaming import returned non-zero"
    tail -5 /tmp/ili2db_stream.err
    FAILURES=1
else
    cat /tmp/ili2db_stream.out
    ROW_COUNT="$(docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
        psql -U ili2db -d ili2db_test -t -A \
        -c "SELECT count(*) FROM ${STREAM_SCHEMA}.sample;")"
    if [ "${ROW_COUNT}" != "20000" ]; then
        echo "FAIL: expected 20000 streamed rows, found ${ROW_COUNT}"
        FAILURES=1
    else
        echo "streaming import ${STREAM_SCHEMA}: 20000 rows"
    fi
fi
docker compose -f "${REPO_DIR}/docker/compose.yml" exec -T postgis \
    psql -U ili2db -d ili2db_test -q \
    -c "DROP SCHEMA IF EXISTS ${STREAM_SCHEMA} CASCADE" >/dev/null 2>&1
rm -f /tmp/ili2db_stream.xtf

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
