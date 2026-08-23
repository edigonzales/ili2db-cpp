#!/usr/bin/env python3
"""Compares a normalized Java oracle schema with the C++ canonical mapping
JSON (inspect-mapping --format canonical-json).

Normalization: data tables only (t_ili2db_* ignored), identifiers lower
cased, column order ignored, logical type families compared, nullability
compared. Exit code 0 on match, 1 on mismatch (prints a diff).
"""

import json
import sys


def load_cpp(path):
    with open(path, encoding="utf-8") as handle:
        data = json.load(handle)
    tables = {}
    for table in data["tables"]:
        columns = {}
        for column in table["columns"]:
            kind = column["logicalKind"]
            columns[column["sqlName"].lower()] = {
                "type": kind,
                "nullable": column.get("nullable", True),
            }
        tables[table["sqlName"].lower()] = columns
    return tables


def load_oracle(path):
    with open(path, encoding="utf-8") as handle:
        data = json.load(handle)
    tables = {}
    for table in data["tables"]:
        if table["name"].startswith("t_ili2db"):
            continue
        columns = {
            column["name"].lower(): {
                "type": column["type"],
                "nullable": column["nullable"],
            }
            for column in table["columns"]
        }
        tables[table["name"].lower()] = columns
    return tables


def main():
    cpp_path, oracle_path = sys.argv[1:3]
    cpp = load_cpp(cpp_path)
    oracle = load_oracle(oracle_path)
    expected_diffs = set()
    if len(sys.argv) > 3:
        with open(sys.argv[3], encoding="utf-8") as handle:
            for line in handle:
                line = line.strip()
                if line and not line.startswith("#"):
                    expected_diffs.add(line)

    failures = []
    for table in sorted(set(cpp) | set(oracle)):
        if table not in cpp:
            failures.append(f"table missing in C++: {table}")
            continue
        if table not in oracle:
            failures.append(f"table missing in Java: {table}")
            continue
        for column in sorted(set(cpp[table]) | set(oracle[table])):
            if column not in cpp[table]:
                failures.append(f"{table}.{column} missing in C++")
                continue
            if column not in oracle[table]:
                failures.append(f"{table}.{column} missing in Java")
                continue
            if cpp[table][column]["type"] != oracle[table][column]["type"]:
                failures.append(
                    f"{table}.{column} type differs: "
                    f"C++ {cpp[table][column]['type']} vs "
                    f"Java {oracle[table][column]['type']}")
            if cpp[table][column]["nullable"] != \
                    oracle[table][column]["nullable"]:
                failures.append(
                    f"{table}.{column} nullability differs: "
                    f"C++ {cpp[table][column]['nullable']} vs "
                    f"Java {oracle[table][column]['nullable']}")

    remaining = [failure for failure in failures
                 if failure not in expected_diffs]
    undocumented = [failure for failure in failures
                    if failure in expected_diffs]
    if undocumented:
        print("documented profile differences:")
        for failure in undocumented:
            print(f"  {failure}")
    if remaining:
        for failure in remaining:
            print(failure)
        return 1
    print("oracle comparison: MATCH")
    return 0


if __name__ == "__main__":
    sys.exit(main())
