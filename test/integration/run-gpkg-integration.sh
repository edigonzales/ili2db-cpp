#!/bin/bash
# Phase 8 GeoPackage integration tests: the local ili2gpkg binary creates
# and fills a GeoPackage file; an INDEPENDENT reader (Python sqlite3 +
# GDAL/ogrinfo when available) validates the container against the OGC
# GeoPackage 1.3 core (06-implementation-phases.md phase 8 exit criteria).
#
# Usage: run-gpkg-integration.sh <import-test-binary> <ili2gpkg-binary>
set -uo pipefail

IMPORT_TEST="${1:?gpkg import test binary required}"
ILI2GPKG_BINARY="${2:?ili2gpkg binary required}"
REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
FAILURES=0
WORK="$(mktemp -d)"

echo "== gpkg_import_test =="
if ! "${IMPORT_TEST}"; then
    echo "FAIL: gpkg_import_test"
    FAILURES=1
fi

# 1. CLI happy path: create-schema + import.
echo "== ili2gpkg create-schema + import (CLI) =="
GPKG="${WORK}/cli.gpkg"
if ! "${ILI2GPKG_BINARY}" create-schema \
        --model "${REPO_DIR}/test/oracle/cross/cross.ili" \
        --dbfile "${GPKG}" >/tmp/ili2db_gpkg_create.out 2>/tmp/ili2db_gpkg_create.err; then
    echo "FAIL: ili2gpkg create-schema"
    cat /tmp/ili2db_gpkg_create.err
    FAILURES=1
elif ! "${ILI2GPKG_BINARY}" import \
        --model "${REPO_DIR}/test/oracle/cross/cross.ili" \
        --dbfile "${GPKG}" --dataset cli-dataset \
        "${REPO_DIR}/test/oracle/cross/cross.xtf" \
        >/tmp/ili2db_gpkg_import.out 2>/tmp/ili2db_gpkg_import.err; then
    echo "FAIL: ili2gpkg import"
    cat /tmp/ili2db_gpkg_import.err
    FAILURES=1
else
    cat /tmp/ili2db_gpkg_import.out
fi

# 2. Independent structural validation (Python sqlite3, no ili2db code).
echo "== independent container validation =="
python3 - "${GPKG}" <<'PYEOF'
import sqlite3
import sys

path = sys.argv[1]
errors = []
connection = sqlite3.connect(path)

app_id = connection.execute("PRAGMA application_id").fetchone()[0]
if app_id != 1196444487:
    errors.append(f"application_id {app_id} != 1196444487 (GPKG)")
user_version = connection.execute("PRAGMA user_version").fetchone()[0]
if user_version != 10300:
    errors.append(f"user_version {user_version} != 10300 (1.3)")

required = {
    "gpkg_spatial_ref_sys",
    "gpkg_contents",
    "gpkg_geometry_columns",
    "gpkg_extensions",
}
tables = {
    row[0]
    for row in connection.execute(
        "SELECT name FROM sqlite_master WHERE type='table'"
    )
}
missing = required - tables
if missing:
    errors.append(f"missing container tables: {sorted(missing)}")

contents = connection.execute(
    "SELECT table_name, data_type FROM gpkg_contents ORDER BY 1"
).fetchall()
if not contents:
    errors.append("gpkg_contents is empty")
for table_name, data_type in contents:
    if data_type not in ("features", "attributes"):
        errors.append(f"{table_name}: invalid data_type {data_type}")

feature_tables = {
    name for name, data_type in contents if data_type == "features"
}
geometry_rows = connection.execute(
    "SELECT table_name, column_name, geometry_type_name, srs_id, z, m "
    "FROM gpkg_geometry_columns"
).fetchall()
for table_name, column_name, type_name, srs_id, z, m in geometry_rows:
    if table_name not in feature_tables:
        errors.append(f"geometry column {table_name}.{column_name} "
                      "registered for a non-feature table")
    if srs_id <= 0:
        errors.append(f"{table_name}.{column_name}: invalid srs_id")
    if z not in (0, 1) or m != 0:
        errors.append(f"{table_name}.{column_name}: invalid z/m flags")
    # The SRS row must exist.
    if connection.execute(
        "SELECT 1 FROM gpkg_spatial_ref_sys WHERE srs_id = ?",
        (srs_id,),
    ).fetchone() is None:
        errors.append(f"missing SRS row for srs_id {srs_id}")

# Sample rows must exist.
if connection.execute("SELECT count(*) FROM suba").fetchone()[0] != 1:
    errors.append("expected 1 row in suba")
if connection.execute("SELECT count(*) FROM address").fetchone()[0] != 1:
    errors.append("expected 1 row in address")

if errors:
    print("FAIL: independent validation errors:")
    for error in errors:
        print(f"  {error}")
    sys.exit(1)
print("independent validation PASSED")
PYEOF
if [ $? -ne 0 ]; then
    FAILURES=1
fi

# 3. GDAL/ogrinfo smoke when available (independent C/C++ reader).
echo "== ogrinfo validation =="
if command -v ogrinfo >/dev/null 2>&1; then
    if ! ogrinfo -ro -so "${GPKG}" >/tmp/ili2db_ogrinfo.out 2>/tmp/ili2db_ogrinfo.err; then
        echo "FAIL: ogrinfo rejected the container"
        cat /tmp/ili2db_ogrinfo.err
        FAILURES=1
    else
        grep -q "suba" /tmp/ili2db_ogrinfo.out
        echo "ogrinfo validation PASSED"
    fi
else
    echo "SKIP: ogrinfo not available"
fi

# 3a. Geometry + curved geometry validation: the arc must arrive as a
#     COMPOUNDCURVE with the exact control point (03 §13.2).
echo "== geometry/curved validation =="
GEO_GPKG="${WORK}/geo.gpkg"
if ! "${ILI2GPKG_BINARY}" create-schema \
        --model "${REPO_DIR}/test/cases/109_geometry/model.ili" \
        --dbfile "${GEO_GPKG}" --default-crs EPSG:21781 \
        >/dev/null 2>&1; then
    echo "FAIL: geometry create-schema"
    FAILURES=1
else
    python3 - "${REPO_DIR}/test/cases/109_geometry/model.ili" > "${WORK}/geo.xtf" <<'PYEOF'
import sys

print('<?xml version="1.0" encoding="UTF-8"?>')
print('<ili:transfer xmlns:ili="http://www.interlis.ch/xtf/2.4/INTERLIS" xmlns:geom="http://www.interlis.ch/geometry/1.0">')
print('<ili:headersection sender="t" version="2.4">')
print('<ili:models><ili:model xmlns="http://www.interlis.ch/xtf/2.4/GeometryModel">GeometryModel</ili:model></ili:models>')
print('</ili:headersection><ili:datasection>')
print('<Objects xmlns="http://www.interlis.ch/xtf/2.4/GeometryModel" ili:bid="b1">')
print('<Geo ili:tid="g1">')
print('<point><geom:coord><geom:c1>2600000.0</geom:c1><geom:c2>1200000.0</geom:c2></geom:coord></point>')
print('<arcPolyline><geom:polyline><geom:coord><geom:c1>2600000.0</geom:c1><geom:c2>1200000.0</geom:c2></geom:coord><geom:arc><geom:a1>2600050.0</geom:a1><geom:a2>1200000.0</geom:a2><geom:c1>2600100.0</geom:c1><geom:c2>1200100.0</geom:c2></geom:arc><geom:coord><geom:c1>2600200.0</geom:c1><geom:c2>1200100.0</geom:c2></geom:coord></geom:polyline></arcPolyline>')
print('</Geo></Objects></ili:datasection></ili:transfer>')
PYEOF
    if ! "${ILI2GPKG_BINARY}" import \
            --model "${REPO_DIR}/test/cases/109_geometry/model.ili" \
            --dbfile "${GEO_GPKG}" --dataset geo-dataset \
            --default-crs EPSG:21781 "${WORK}/geo.xtf" \
            >/dev/null 2>&1; then
        echo "FAIL: geometry import"
        FAILURES=1
    else
        python3 - "${GEO_GPKG}" <<'PYEOF'
import sqlite3
import sys

connection = sqlite3.connect(sys.argv[1])
row = connection.execute(
    "SELECT extension_name FROM gpkg_extensions "
    "WHERE extension_name = 'gpkg_geom_compoundcurve'"
).fetchone()
if row is None:
    print("FAIL: missing gpkg_geom_compoundcurve extension row")
    sys.exit(1)
type_row = connection.execute(
    "SELECT geometry_type_name FROM gpkg_geometry_columns "
    "WHERE column_name = 'arcpolyline'"
).fetchone()
if type_row is None or type_row[0] != "COMPOUNDCURVE":
    print("FAIL: arcline geometry_type_name != COMPOUNDCURVE")
    sys.exit(1)
print("gpkg_extensions/geometry_columns PASSED")
PYEOF
        if [ $? -ne 0 ]; then
            FAILURES=1
        fi
        if command -v ogrinfo >/dev/null 2>&1; then
            if ! ogrinfo -ro "${GEO_GPKG}" geo_arcpolyline -al \
                    >/tmp/ili2db_ogrinfo_geo.out 2>&1; then
                echo "FAIL: ogrinfo could not read the curved layer"
                FAILURES=1
            elif ! grep -q "CIRCULARSTRING (2600000 1200000,2600050 1200000,2600100 1200100)" \
                    /tmp/ili2db_ogrinfo_geo.out; then
                echo "FAIL: arc control point lost (ogrinfo)"
                grep "CIRCULARSTRING" /tmp/ili2db_ogrinfo_geo.out | head -2
                FAILURES=1
            else
                echo "ogrinfo curved geometry PASSED (arc preserved)"
            fi
        fi
    fi
fi

# 4. Foreign-file protection (05 §6.2).
echo "== foreign sqlite file protection =="
FOREIGN="${WORK}/foreign.sqlite"
python3 -c "import sqlite3; c=sqlite3.connect('${FOREIGN}'); c.execute('CREATE TABLE t(x)'); c.commit()"
if "${ILI2GPKG_BINARY}" create-schema \
        --model "${REPO_DIR}/test/oracle/cross/cross.ili" \
        --dbfile "${FOREIGN}" >/dev/null 2>/tmp/ili2db_foreign.err; then
    echo "FAIL: create-schema accepted a foreign SQLite file"
    FAILURES=1
elif ! grep -q "not a GeoPackage container" /tmp/ili2db_foreign.err; then
    echo "FAIL: unexpected error for foreign file:"
    cat /tmp/ili2db_foreign.err
    FAILURES=1
else
    echo "foreign file protection PASSED"
fi

rm -rf "${WORK}"
if [ "${FAILURES}" -ne 0 ]; then
    echo "GeoPackage integration tests FAILED"
    exit 1
fi
echo "GeoPackage integration tests PASSED"
exit 0
