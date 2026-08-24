#!/usr/bin/env python3
"""Compares two normalized created-schema descriptions (phase 5 oracle):
the schema C++ ili2pg created against the schema Java ili2pg created for
the same model (07-test-and-compatibility-strategy.md §8).

Compared: data table names (t_ili2db_* excluded), column names
(case-sensitively), logical type families and nullability; the metadata
table name sets must match exactly (the pinned Java version creates
exactly the compatibility set for PostgreSQL).
"""

import json
import sys


def load(path):
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def tables_of(description):
    tables = {}
    for table in description["tables"]:
        if table["name"].startswith("t_ili2db"):
            continue
        columns = {}
        for column in table["columns"]:
            # Column names are compared case-sensitively: the C++ schema
            # stores Java's catalog casing (lower-case system columns), so
            # both descriptions must be byte-identical here (ADR-0003).
            columns[column["name"]] = {
                "type": column["type"],
                "nullable": column["nullable"],
            }
        tables[table["name"].lower()] = columns
    return tables


def main():
    cpp_path, oracle_path = sys.argv[1:3]
    cpp = load(cpp_path)
    oracle = load(oracle_path)

    cpp_tables = tables_of(cpp)
    oracle_tables = tables_of(oracle)

    failures = []
    for table in sorted(set(cpp_tables) | set(oracle_tables)):
        if table not in cpp_tables:
            failures.append(f"table missing in C++-created schema: {table}")
            continue
        if table not in oracle_tables:
            failures.append(f"table missing in Java-created schema: {table}")
            continue
        for column in sorted(set(cpp_tables[table]) | set(oracle_tables[table])):
            if column not in cpp_tables[table]:
                failures.append(f"{table}.{column} missing in C++")
                continue
            if column not in oracle_tables[table]:
                failures.append(f"{table}.{column} missing in Java")
                continue
            if cpp_tables[table][column]["type"] != oracle_tables[table][column]["type"]:
                failures.append(
                    f"{table}.{column} type differs: "
                    f"C++ {cpp_tables[table][column]['type']} vs "
                    f"Java {oracle_tables[table][column]['type']}")
            if cpp_tables[table][column]["nullable"] != \
                    oracle_tables[table][column]["nullable"]:
                failures.append(
                    f"{table}.{column} nullability differs: "
                    f"C++ {cpp_tables[table][column]['nullable']} vs "
                    f"Java {oracle_tables[table][column]['nullable']}")

    # Metadata table sets must match: the pinned Java version creates
    # exactly the ten tables of the compatibility set for PostgreSQL
    # (09-feature-matrix.md §8, ADR-0003). A subset rule can be
    # reintroduced for GeoPackage in phase 8 if Java adds extra tables
    # there.
    cpp_meta = set(table.lower() for table in cpp["metadataTables"])
    oracle_meta = set(table.lower() for table in oracle["metadataTables"])
    if cpp_meta != oracle_meta:
        failures.append(
            f"metadata tables differ: C++ {sorted(cpp_meta)} vs "
            f"Java {sorted(oracle_meta)}")

    if failures:
        print("created-schema oracle comparison FAILED:")
        for failure in failures:
            print(f"  {failure}")
        return 1
    print("created-schema oracle comparison PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
