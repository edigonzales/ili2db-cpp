#!/usr/bin/env python3
"""Normalizes a dumped ili2db schema into a comparable JSON description.

Inputs (tab separated):
  tables.tsv   table_name
  columns.tsv  table_name, column_name, data_type, is_nullable, ordinal
  meta.tsv     T_ILI2DB_* tablenames

The normalization drops identifier quoting, whitespace and index-level
details; it keeps table/column names, logical type families and
nullability — the same contract the C++ canonical mapping JSON provides.
"""

import json
import sys


def read_tsv(path):
    rows = []
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            line = line.rstrip("\n")
            if not line:
                continue
            rows.append(line.split("\t"))
    return rows


def normalize_type(data_type: str) -> str:
    data_type = data_type.lower()
    if data_type == "character varying":
        return "string"
    if data_type == "text":
        return "string"
    if data_type == "bigint":
        return "int64"
    if data_type in ("integer", "smallint"):
        return "int32"
    if data_type == "numeric":
        return "decimal"
    if data_type == "boolean":
        return "boolean"
    if data_type == "uuid":
        return "uuid"
    if data_type == "date":
        return "date"
    if data_type in ("time without time zone",):
        return "time"
    if data_type in ("timestamp without time zone",):
        return "timestamp"
    if data_type == "bytea":
        return "binary"
    if data_type == "xml":
        return "xml"
    if data_type == "double precision":
        return "double"
    if data_type == "user-defined":  # geometry
        return "geometry"
    return data_type


def main():
    tables_path, columns_path, meta_path, case_name, out_path = sys.argv[1:6]
    tables = [row[0].strip().lower() for row in read_tsv(tables_path)]
    columns = {}
    for row in read_tsv(columns_path):
        table, column, data_type, nullable, ordinal = row[0], row[1], row[2], row[3], row[4]
        columns.setdefault(table, []).append({
            # Case preserved: the phase-5 created-schema comparison checks
            # exact catalog casing (Java: lower-case system columns);
            # phase-3 plan comparisons lower-case on their side.
            "name": column,
            "type": normalize_type(data_type),
            "nullable": nullable == "YES",
            "ordinal": int(ordinal),
        })
    meta = [row[0].strip().lower() for row in read_tsv(meta_path)]

    description = {
        "case": case_name,
        "tables": [
            {
                "name": table,
                "columns": sorted(columns.get(table, []),
                                  key=lambda column: column["ordinal"]),
            }
            for table in tables
        ],
        "metadataTables": meta,
    }
    with open(out_path, "w", encoding="utf-8") as handle:
        json.dump(description, handle, indent=2, sort_keys=True)
        handle.write("\n")


if __name__ == "__main__":
    main()
