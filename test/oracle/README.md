# Java-Oracle- und Differentialtests (07-test-and-compatibility-strategy.md §8)

Die Java-Referenzimplementierung `claeis/ili2db` (Commit
`ed9e7c20c9148b02d42e1846e2c5c555341aa257`) dient als Verhaltens-Oracle.
Die Differentialtests laufen **ohne DB-I/O im C++-Produktcode**: Java
erzeugt das Schema in einer temporären Datenbank (Docker-PostGIS,
`docker/compose.yml`), ein Harness normalisiert Struktur und
`T_ILI2DB_*`-Metadaten in eine Schema-Beschreibung und vergleicht sie mit
dem normalisierten C++-Plan aus `inspect-mapping --format canonical-json`.

## Voraussetzungen

- JDK 8/11 (Gradle 5.4.1 der Baseline unterstützt kein neueres JDK)
- gebautes Java-`ili2pg`-Bindist (`gradlew ili2pgBindist`, Ergebnis in
  `dist/`)
- Docker mit der gepinnten PostGIS-Instanz (`docker/compose.yml`)

## Ablauf

```bash
./test/oracle/run-java-ili2pg.sh <casename> <modelfile>
```

1. Startet die PostGIS-Instanz und wartet auf den Healthcheck.
2. Legt ein isoliertes Schema pro Fall an.
3. Führt Java `ili2pg --schemaimport` mit smart2-Profil aus.
4. Dump: Tabellen/Spalten/FKs (information_schema) + `T_ILI2DB_*`-Zeilen.
5. Normalisiert beides zu `normalized-schema.json`.
6. Vergleicht mit dem normalisierten C++-Plan (ctest:
   `ili2db_oracle_compare`, überspringt sich selbst, wenn Voraussetzungen
   fehlen).

## Pinning

Oracle-Version und Commit sind fixiert (11-source-baseline.md). Upgrades
sind eigene PRs, weil sie Goldens verändern können.

## Erlaubte Unterschiede (07 §8.4)

Nur dokumentierte Profil-Differenzen, z. B. nicht implementierte
Komfort-Indizes oder Kommentare; jede Differenz braucht eine
Decision-/Issue-ID und einen Regressionstest. Erste dokumentierte
Profil-Entscheide: `docs/decisions/ADR-0001-smart2-v1-profile.md`.
