# ADR-0001 – smart2-v1 Vererbungs- und Storage-Profil

Status: akzeptiert
Datum: 2026-08-23
Phase: 3

## Kontext

Das Profil `ili2db-smart2-v1` bildet INTERLIS-Vererbung, Structures,
Collections, Referenzen und Assoziationen relational ab. Die
Java-Referenzimplementierung (`claeis/ili2db`, Commit
`ed9e7c20c9148b02d42e1846e2c5c555341aa257`) wurde als Verhaltens-Oracle
quelltextlich analysiert (`Viewable2TableMapper.doSmart2`,
`FromIliRecordConverter`). Ziel: smart2-kompatible beobachtbare Schemata,
nicht identische interne Zwischenschritte (00-scope §4.1).

## Entscheidungen

1. **Vererbung (doSmart2)**: jede konkrete Klasse erhält eine eigene
   Tabelle (`NewAndSubclass`); abstrakte Klassen erhalten keine Tabelle
   (`Subclass`); die Attribute **aller** Vorfahren werden in jede konkrete
   Nachfahren-Tabelle **kopiert** (eigene Attribute zuerst, dann Vorfahren
   vom direkten Parent aufwärts; Java-`doSmart2`-Kopiermenge).
   Es entstehen **keine** Shared-ID-FK-Ketten; `T_Type`-Mechanik ist
   implementiert, greift aber in der Standardkonfiguration nie.
2. **Structures**: **eine Tabelle pro konkreter Structure-Klasse** (nicht
   pro Attribut); Parent-Spalten pro (Owner-Tabelle, Attribut)
   `<parenttabelle>_<attribut>` (FK, nullable, Rohname ohne
   Reserved-Word-Präfix); `T_Seq` (nullable); Attribute der
   Structure-Kette (eigene zuerst, abstrakte Basen kopiert). Polymorphe/
   rekursive Structure-Attribute → fail closed.
3. **Primitive Collections**: Tabelle pro (Owner-Klasse, Attribut-Pfad) mit
   `T_Id`, `T_basket`, `T_Seq`, Parent-Spalte (FK, NOT NULL), Wert-Spalte
   (Attributname, Elementtyp). `T_Seq` existiert immer.
4. **Referenzen (2.4) und Rollen**: intern mit genau einem konkreten Ziel →
   eine FK-Spalte (Attribut-/Rollenname); polymorph → eine FK-Spalte pro
   konkretem Ziel `<name>_<zieltabelle>`; extern → varchar(255) ohne FK
   (siehe Abweichung unten); ordered → `<rolle>_T_Seq` **wenn die
   Gegenrolle ordered ist** (Java-Regel).
   Nullability (Java-beobachtet): Assoziationstabellen-Rollen NOT NULL;
   eingebettete Rollen nach Kardinalität (min>0 → NOT NULL);
   Referenzattribute immer nullable.
5. **Lightweight-Assoziationen** (binär, ohne Attribute, nicht beidseitig
   mehrwertig): keine Tabelle; **genau eine** Rolle wird eingebettet —
   die erste Rolle (Deklarationsreihenfolge) mit max ≤ 1 — in die Klasse
   der Gegenrolle (Spaltenname = Rollenname).
6. **PropertyMappingId-Schema**: `id = <PropertyFqn>@<TableId>` (bei
   polymorphen Referenzen zusätzlich `+<Zielklasse>`), da smart2 dieselbe
   Property in mehrere Tabellen kopiert.
7. **LIST/BAG OF REFERENCE TO (2.4)**: Collection-Tabelle mit
   Int64-Wertspalte + FK bei genau einem konkreten Ziel (Java), sonst
   String (TID lexikalisch).
8. **SQL-Reserved-Words**: Namensbestandteile, die in der
   Java-Keyword-Union (SQL:2003 + PostgreSQL + SQLite + MSSQL + MySQL +
   Oracle + `TEXT`) vorkommen, erhalten deterministisch das Präfix `a`
   (Java-`makeValidSqlName`); gilt für Tabellen- und Spaltennamen, nicht
   für Parent-Spalten (dort Rohname) und Systemspalten.

## Abweichungen vom Java-Default (bewusst)

- **Externe Referenzen**: 03 §11.2 verlangt lexikalische OID-Speicherung
  ohne FK; Java-Default (`createExtRef=false`) speichert interne SQL-IDs.
  Das C++-Profil folgt der Spezifikation (varchar(255), kein FK).
  Dokumentiert in `test/oracle/expected-diffs/310_reference_external.txt`;
  Oracle-Test läuft grün.

## Interoperabilitätsauswirkung

- Der Oracle-Differentialtest (`ili2db_oracle_compare`,
  `test/oracle/run-oracle-tests.sh`) vergleicht Java-`--schemaimport`
  (smart2, `--createBasketCol --createFk --createFkIdx`) gegen den
  C++-Plan: **24/24 Fälle MATCH** (Tabellen, Spalten, Typfamilien,
  Nullability; Spaltenreihenfolge wird normalisiert, da Java in
  Modell-Deklarationsreihenfolge plant und C++ deterministisch nach FQN).
- Keine Verwendung von Arrays/JSON; PostgreSQL- und GeoPackage-Mapping
  bleiben strukturell identisch (BackendCapabilities beeinflussen nur
  UUID/Identifier).

## Testfälle

`test/cases/3xx/*` (24 positive + 3 negative Mappingfälle), Goldens je
Backend, Validator-Negativtests; Oracle-Harness `test/oracle/`.
