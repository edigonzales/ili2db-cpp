# ADR-0004 – Import-Pipeline (Phase 6)

Status: akzeptiert
Datum: 2026-08-24
Phase: 6

## Kontext

Phase 6 importiert XTF 2.3/2.4 streamend in ein neu erstelltes
PostgreSQL-Schema. Die gepinnte iox-cpp-Baseline definiert die
IOM-Repräsentation; mehrere ihrer Verhaltensweisen sind für den Import
verbindlich oder erzwingen bewusste Anpassungen (AGENTS.md §7/§9).

## Entscheidungen

1. **Eine Transaktion pro Transfer** (04 §4): Erfolg → Commit am
   Transferende, Fehler → Rollback; `Transaction`-Destruktor rollt
   unfertige Transaktionen zurück.
2. **T_Id-Vergabe via `nextval('t_ili2db_seq')`** pro Objekt
   (`PgIdGenerator`, ADR-0003); Block-/HiLo-Optimierung erst nach
   Profiling.
3. **Reader-Vertrag** (`IlicXtfReader`, model-aware): Klassen strikt
   (`rejectUnknownClasses`), Topics strikt; **Properties lenient**, weil
   eingebettete Assoziationsattribute für die Baseline keine
   Modell-Properties sind. Das Fail-Closed gegen stillschweigend
   fallengelassene Werte übernimmt deshalb der Encoder: Attribute, die
   das Mapping nicht abdeckt, sind `TransferError` mit XTF-Position.
4. **IOM-Shape-Adapter**: Die Baseline liefert 0..1-Structures als
   Member-Objekt-Listen (flach) und Embedded-Association-Payloads
   ebenso (erstes Member trägt die Referenz). Die Row-Encoder
   normalisieren diese lokal zu instanzförmigen Objekten
   (`buildInstance`); kanonische Geometrie-Objekte bleiben opaque.
   LIST/BAG-of-Structures kommen als Instanzobjekte an.
5. **Interne Referenzen** (04 §13.2): Insert mit NULL, Patch per
   `UPDATE <table> SET <col>=$1 WHERE <t_id>=$2` sobald die Ziel-TID
   importiert ist (`DeferredReferenceQueue`); unaufgelöst am
   Transferende → `ReferenceResolutionError`. Externe Referenzen und
   mehrzielige Referenz-Collections bleiben lexikalisch (TID-Text).
6. **`SqlDialect::renderColumnUpdate(table, column)`** statt des
   doc-08-Namens `renderDeferredReferenceUpdate(ReferenceMapping)`: das
   Spalten-Paar deckt auch Referenz-Collections ab (dokumentierte
   Abweichung von 08 §D.32).
7. **Mapping-Core-Korrektur**: Assoziationen mit eigenen Attributen
   erhalten immer eine eigene Tabelle (04 §14.2, Java-Oracle
   verifiziert); der Planner embeddede sie zuvor und liess die
   Attribute weg.
8. **CollectionMapping-Erweiterung** (`referenceValues`,
   `externalReferenceValues`, additiv): Referenz-Collections (2.4)
   unterscheiden interne Auflösung von lexikalischer Speicherung.
   Externe Referenz-Collections in Int64-Speicherung scheitern
   geschlossen (nicht im MVP-Korpus).
9. **LIST-Positionen 0-basiert** (`T_Seq` = 0..n-1), in Tests fixiert
   (04 §12).
10. **Metadata-Writer ohne iox-Abhängigkeit**: Dataset/Basket werden
    über `ImportMetadataWriter` (Transfer-Interface) geschrieben; der
    PostgreSQL-Adapter nutzt `MetadataRepository` (02 §3.1).
11. **UUID-OIDs** normalisiert (Kleinschreibung) als native `uuid`
    gebunden; Text-OIDs lexikalisch (03 §8).

## Interoperabilitätsauswirkung

- Katalogzustand nach Import ist für die getesteten Fälle mit Java
  identisch (gleiche Zeilen, gleiche IDs-Semantik, Basket/Dataset-Metadaten).
- Enum-Werte werden lexikalisch gespeichert; die Baseline meldet
  unübersetzte Enum-Pfade als Warnung (Wert bleibt erhalten).
- FK-/Index-Namen langer Referenz-Collections überschreiten das
  PostgreSQL-Identifier-Limit und werden vom Server gekürzt
  (bekannte Phase-3-Naming-Lücke, siehe 10-open-decisions).

## Testfälle

`pg_import_test` (flach, OID/UUIDOID, smart2-Vererbung, Structure,
primitive Collection, interne/Forward-Referenzen, Referenz-Collections,
Assoziationen standalone/embedded leichtgewichtig/embedded mit
Attributen, Geometrien inkl. verlustfreiem Arc-Roundtrip, Rollback bei
doppelter TID), CLI-Smoke, Streaming-Fall mit 20000 Objekten.
