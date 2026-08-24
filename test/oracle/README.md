# Java-Oracle- und Differentialtests (07-test-and-compatibility-strategy.md §8)

Die Java-Referenzimplementierung `claeis/ili2db` (Commit
`ed9e7c20c9148b02d42e1846e2c5c555341aa257`) dient als Verhaltens-Oracle.
Die Differentialtests laufen **ohne DB-I/O im C++-Produktcode**: Java
erzeugt das Schema in einer temporären Datenbank (Docker-PostGIS,
`docker/compose.yml`), ein Harness normalisiert Struktur und
`T_ILI2DB_*`-Metadaten in eine Schema-Beschreibung und vergleicht sie mit
dem normalisierten C++-Plan aus `inspect-mapping --format canonical-json`.

## Voraussetzungen

- **JDK**: zum Bauen des Bindists JDK 8–11 (Gradle-5.4.1-Baseline der
  gepinnten Java-Version), zum Ausführen des Harness JDK 8–17. Kompatible
  Versionen z. B. via SDKMAN: `sdk list java` (Kandidaten unter
  `~/.sdkman/candidates/java/`, etwa `8.0.412-zulu`, `11.0.22-tem`,
  `17.0.10-tem`); Auswahl über `JAVA_HOME`.
- **Java-Checkout** (eigener Klon ausserhalb dieses Repos):

  ```bash
  git clone https://github.com/claeis/ili2db.git ili2db-oracle
  cd ili2db-oracle && git checkout ed9e7c20c9148b02d42e1846e2c5c555341aa257
  ```

- **Bindist**: `./gradlew ili2pgBindist` (ohne installiertes `rst2html`:
  `./gradlew ili2pgBindist -x usrdoc`); danach `dist/ili2pg-5.5.3-SNAPSHOT.zip`
  nach `dist/` entpacken, sodass `dist/ili2pg-5.5.3-SNAPSHOT.jar` und
  `dist/libs/` entstehen — dieses Verzeichnis ist `ILI2DB_ORACLE_DIST`.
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

Ab Phase 5 enthält `ili2db_oracle_compare` zusätzlich den Vergleich der
**tatsächlich erzeugten** Schemata: `run-create-schema-oracle.sh` lässt
C++ `ili2pg create-schema` und Java `ili2pg --schemaimport` denselben
Mini-Fall (300) in getrennten Schemata anlegen und vergleicht die
normalisierten Strukturen (`compare-created-schema.py`), Spaltennamen
case-sensitiv. Die gepinnte Java-Version erzeugt für PostgreSQL exakt
die zehn Metadaten-Tabellen des Compatibility-Sets, daher gilt hier
Mengengleichheit; für GeoPackage (Phase 8) bleibt die Subset-Regel
(09-feature-matrix.md §8, ADR-0003).

## Pinning

Oracle-Version und Commit sind fixiert (11-source-baseline.md). Upgrades
sind eigene PRs, weil sie Goldens verändern können.

## Erlaubte Unterschiede (07 §8.4)

Nur dokumentierte Profil-Differenzen, z. B. nicht implementierte
Komfort-Indizes oder Kommentare; jede Differenz braucht eine
Decision-/Issue-ID und einen Regressionstest. Erste dokumentierte
Profil-Entscheide: `docs/decisions/ADR-0001-smart2-v1-profile.md`.
