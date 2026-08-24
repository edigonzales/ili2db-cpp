# ADR-0003 – PostgreSQL-Schemaerzeugung und Metadaten-Writer (Phase 5)

Status: akzeptiert
Datum: 2026-08-24
Phase: 5

## Kontext

Phase 5 erzeugt erstmals ein echtes PostgreSQL/PostGIS-Schema aus dem
Mapping-Plan (`ili2pg create-schema`) und persistiert die
`T_ILI2DB_*`-Metadaten. Java ili2db dient als Verhaltens-Oracle; mehrere
Java-Verhaltensweisen sind für das supported Profile nicht
interoperabilitätsrelevant oder bewusst enger gefasst (AGENTS.md §7:
„Ist dieses Java-Verhalten für den supported profile fachlich oder
interoperabilitätsrelevant?“).

## Entscheidungen

1. **T_Id als `t_id bigint DEFAULT nextval('t_ili2db_seq')`**. Java
   erzeugt pro Schema eine geteilte Sequenz `t_ili2db_seq` (nicht
   owned) und defaultet die `t_id`-Spalten der Objekttabellen darauf;
   Metadaten-`t_id` sind plain bigint ohne Default. C++ bildet das
   exakt ab (Schema-IR: `Column.autoIncrement` + vom Lowerer gesetzte
   Default-Expression, Sequenz wird vor den Tabellen gerendert, weil
   PostgreSQL den `regclass`-Cast beim CREATE TABLE auflöst). Import
   (Phase 6) schreibt T_Id wie Java explizit.
2. **Systemspaltennamen in Kleinschreibung** (`t_id`, `t_basket`,
   `t_ili_tid`, `t_seq`, `t_type`). Java erzeugt die Spalten unquoted
   (Katalogform klein); wäre C++ bei `"T_Id"` (quoted) geblieben,
   würden Javas unquoted Queries (`SELECT t_id …`) gegen C++-erzeugte
   Schemata scheitern — nachgewiesen und behoben. Der
   Created-Schema-Oracle-Vergleich prüft Spaltennamen deshalb
   case-sensitiv.
3. **Metadaten-Spaltennamen in Kleinschreibung**. Java erzeugt
   `t_ili2db_*`-Spalten unquoted (CamelCase im DDL-Text, Kleinbuchstaben
   im Katalog); C++ schreibt die katalog-identische Kleinschreibung
   direkt. Beide Richtungen lesen mit unquoted Namen ⇒ identischer
   Katalogzustand. **Korrektur in ADR-0005**: die exakten
   Spaltenlayouts der gepinnten Java-Version wurden per Cross-Tests
   abgeglichen und übernommen (u. a. `setting` statt `settingValue`,
   `colowner` statt `owner`, `baseclass` statt `superclass`).
4. **Settings-Tags unter `ch.interlis.ili2db.cpp.*`**. Das MVP schreibt
   nur diesen Namensraum plus den Profil-Eintrag; Java toleriert
   unbekannte Settings-Rows beim Lesen (Beweis: Phase-7-Cross-Tests).
5. **Kein GiST-Geometrie-Index im MVP-Create** (05 §5.7 ist SHOULD;
   Java-Default `createGeomIdx=on` erzeugt ihn). Indizes ändern keine
   Mapping-Semantik; das IR unterstützt `IndexKind::Spatial` bereits,
   die Planung folgt mit einer expliziten Option. Bis dahin erzeugt C++
   keine Geometrie-Indizes.
6. **Keine zusätzlichen Metadaten-Tabellen im MVP**. Die gepinnte
   Java-Version erzeugt für PostgreSQL exakt die zehn Tabellen des
   Compatibility-Sets (09 §8) — der Oracle-Vergleich prüft die
   C++-Menge deshalb gleich und nicht nur als Teilmenge; die
   Subset-Regel bleibt für GPKG (Phase 8) relevant.
7. **`T_ILI2DB_TABLE_PROP` nur für Nicht-Objekt-Tabellen** mit dem
   Java-Tag `ch.ehi.ili2db.tableKind` (ASSOCIATION/STRUCTURE);
   `T_ILI2DB_COLUMN_PROP`/`T_ILI2DB_TRAFO` bleiben zunächst leer
   (Writer-Gerüst vorhanden, Inhalte folgen bedarfsgetrieben in
   Phase 6/7).
8. **Schema-Erzeugung in einer Transaktion**; Tabellenreihenfolge
   topologisch nach FK-Abhängigkeiten sortiert (deterministisch,
   stabile Tie-Breaks über die Planner-Reihenfolge), damit PostgreSQL
   die DDL ohne ALTER-Nachpass akzeptiert.
9. **PostGIS-Check statt Extension-Create**: `CREATE EXTENSION IF NOT
   EXISTS postgis` nur mit explizitem `--create-postgis-extension`,
   sonst klarer Fehler (05 §5.3).

## Interoperabilitätsauswirkung

- Katalogstruktur (Tabellen/Spalten/Typen/Nullability, Spalten-Case,
  geteilte `t_ili2db_seq`) ist für die getesteten Fälle mit Java
  identisch; der Created-Schema-Oracle-Vergleich prüft Spaltennamen
  case-sensitiv (ADR-0003).
- Fehlende GiST-Indizes sind für Import/Export nicht mappingrelevant;
  Java liest/schreibt solche Schemata ohne Einschränkung.
- Unbekannte `ch.interlis.ili2db.cpp.*`-Settings werden von Java
  ignoriert; die C++-eigenen Leser sind die einzigen Konsumenten.

## Testfälle

DDL-Goldens (`expected-ddl-postgres.sql`), Schema-Lowerer-Unit-Tests,
MappingCatalog-Tests, PostgreSQL-Integrationstest
(`ili2db_pg_integration`: Create → Introspektion → Metadaten-Read-Back →
Fehlerfall), Oracle-Vergleich der erzeugten Schemata
(`run-create-schema-oracle.sh`, Mini-Fall 300).
