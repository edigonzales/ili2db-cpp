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

1. **T_Id als `bigserial`**. Java verwendet für PostgreSQL-Objekttabellen
   `BIGSERIAL`; das C++-Schema-IR modelliert dies als
   `Column.autoIncrement` (Int64). Import (Phase 6) schreibt T_Id
   explizit wie Java; die Sequenz ist nur Fallback.
2. **Metadaten-Spaltennamen in Kleinschreibung**. Java erzeugt
   `t_ili2db_*`-Spalten unquoted (CamelCase im DDL-Text, Kleinbuchstaben
   im Katalog); C++ schreibt die katalog-identische Kleinschreibung
   direkt. Beide Richtungen lesen mit unquoted Namen ⇒ identischer
   Katalogzustand.
3. **Settings-Tags unter `ch.interlis.ili2db.cpp.*`**. Das MVP schreibt
   nur diesen Namensraum plus den Profil-Eintrag; Java toleriert
   unbekannte Settings-Rows beim Lesen (Beweis: Phase-7-Cross-Tests).
4. **Kein GiST-Geometrie-Index im MVP-Create** (05 §5.7 ist SHOULD;
   Java-Default `createGeomIdx=on` erzeugt ihn). Indizes ändern keine
   Mapping-Semantik; das IR unterstützt `IndexKind::Spatial` bereits,
   die Planung folgt mit einer expliziten Option. Bis dahin erzeugt C++
   keine Geometrie-Indizes.
5. **Keine `t_ili2db_import*`-/`t_ili2db_meta_attrs`-/`t_ili2db_nls`-
   Tabellen im MVP**. Der Writer unterstützt das Compatibility-Set der
   Feature-Matrix (09 §8); die Oracle-Vergleiche prüfen die C++-Menge
   als Teilmenge des Java-Schemas.
6. **`T_ILI2DB_TABLE_PROP` nur für Nicht-Objekt-Tabellen** mit dem
   Java-Tag `ch.ehi.ili2db.tableKind` (ASSOCIATION/STRUCTURE);
   `T_ILI2DB_COLUMN_PROP`/`T_ILI2DB_TRAFO` bleiben zunächst leer
   (Writer-Gerüst vorhanden, Inhalte folgen bedarfsgetrieben in
   Phase 6/7).
7. **Schema-Erzeugung in einer Transaktion**; Tabellenreihenfolge
   topologisch nach FK-Abhängigkeiten sortiert (deterministisch,
   stabile Tie-Breaks über die Planner-Reihenfolge), damit PostgreSQL
   die DDL ohne ALTER-Nachpass akzeptiert.
8. **PostGIS-Check statt Extension-Create**: `CREATE EXTENSION IF NOT
   EXISTS postgis` nur mit explizitem `--create-postgis-extension`,
   sonst klarer Fehler (05 §5.3).

## Interoperabilitätsauswirkung

- Katalogstruktur (Tabellen/Spalten/Typen/Nullability) ist für die
  getesteten Fälle mit Java identisch (Oracle-Vergleich der erzeugten
  Schemata, Phase 5).
- Fehlende GiST-Indizes und fehlende `t_ili2db_import*`-Tabellen sind
  für Import/Export nicht mappingrelevant; Java liest/schreibt solche
  Schemata ohne Einschränkung.
- Unbekannte `ch.interlis.ili2db.cpp.*`-Settings werden von Java
  ignoriert; die C++-eigenen Leser sind die einzigen Konsumenten.

## Testfälle

DDL-Goldens (`expected-ddl-postgres.sql`), Schema-Lowerer-Unit-Tests,
MappingCatalog-Tests, PostgreSQL-Integrationstest
(`ili2db_pg_integration`: Create → Introspektion → Metadaten-Read-Back →
Fehlerfall), Oracle-Vergleich der erzeugten Schemata
(`run-create-schema-oracle.sh`, Mini-Fall 300).
