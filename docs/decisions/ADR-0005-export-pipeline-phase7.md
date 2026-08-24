# ADR-0005 – Export-Pipeline und Java-Cross-Matrix (Phase 7)

Status: akzeptiert
Datum: 2026-08-24
Phase: 7

## Kontext

Phase 7 macht PostgreSQL bidirektional: Export aus einer bestehenden DB
und der erste vollständige Roundtrip, inklusive Java-Cross-Tests
(B/C/D). Die Cross-Tests haben mehrere Abweichungen der bis dahin
angenommenen `T_ILI2DB_*`-Layouts von der gepinnten Java-Version
aufgedeckt (ADR-0003 wird hiermit korrigiert).

## Entscheidungen

1. **Metadaten-Layouts exakt nach gepinnter Java-Version** (Katalog
   direkt abgeglichen, ADR-0003-Korrektur):
   `t_ili2db_settings(tag, setting)`, `t_ili2db_trafo(iliname, tag,
   setting)`, `t_ili2db_classname(iliname, sqlname)`,
   `t_ili2db_attrname(iliname, sqlname, colowner, target)`,
   `t_ili2db_inheritance(thisclass, baseclass)`,
   `t_ili2db_model(filename, iliversion, modelname, content,
   importdate)`, `t_ili2db_table_prop(tablename, tag, setting)`,
   `t_ili2db_column_prop(tablename, subtype, columnname, tag, setting)`,
   `t_ili2db_basket(t_id, dataset, topic NOT NULL, t_ili_tid,
   attachmentkey NOT NULL, domains)`; `t_ili2db_dataset` nur mit PK
   (kein UNIQUE auf datasetname).
2. **verifyMapping mit Subset-Semantik**: Jede vom Plan benötigte
   Class-/Attr-/Inheritance-Zeile muss identisch gespeichert sein;
   Zusatzzeilen fremder Werkzeuge (z. B. abstrakte Klassen bei Java)
   werden toleriert. Der Profil-Tag wird nur geprüft, wenn unser Writer
   ihn geschrieben hat.
3. **Export-Replanning**: Das MappingCatalog entsteht durch
   Re-Kompilieren der gespeicherten Modellinhalte
   (`t_ili2db_model.content`) plus Re-Planning mit den gespeicherten
   Settings (`defaultCrs`); `verifyMapping` sichert die
   Übereinstimmung mit der DB. Export braucht deshalb keine
   Mappingflags (05 §8); ohne gespeicherten Inhalt sind `--model`-Dateien
   Pflicht.
4. **Deterministische Exportreihenfolge**: Klassen topologisch nach
   Referenzzielen (FQN als stabiler Tie-Break), Objekte nach `t_id`,
   Structures/Collections nach `t_seq, t_id` (04 §20). NOT-NULL-
   Referenzspalten treffen dadurch nie auf Forward-References.
5. **Java-kompatible Transferformen im Export**: eingebettete
   Assoziationen unter dem Kurznamen der Assoziation (REF am Attribut,
   XTF-2.4 mit Modell-Namespace `http://www.interlis.ch/xtf/2.4/<Model>`);
   Structures als klassengetaggte Instanzobjekte; BID aus
   `t_ili_tid` oder synthetisch `b<t_id>` (Java persistiert die BID
   nicht immer).
6. **Standalone Assoziationen** (ohne Max-1-Rolle) werden als
   eigenständige Objekte exportiert; der gepinnte iox-Writer verlangt
   dafür eine TID, Javas Validator verbietet sie bei Assoziationen —
   dokumentierter Toolchain-Konflikt, Assoziationen sind deshalb aus der
   Java-Cross-Matrix ausgenommen (10-open-decisions).
7. **XTF-Version**: 2.4, wenn eines der Modelle 2.4 ist, sonst 2.3.
8. **Enum-Werte** werden lexikalisch gespeichert und exportiert, wie
   der Reader sie liefert; Kurznamen („red“) roundtrippen sauber,
   fremde FQN-Pfade bleiben beim Import mit Warnung erhalten, werden
   vom gepinnten Writer aber abgelehnt.

## Interoperabilitätsauswirkung

- Cross-Matrix **B, C, D grün** (Java create/import → C++ export →
  C++ re-import; C++ create/import → Java export → Java re-import;
  Java create → C++ import → C++ export) für das deklarierte Cross-Modell
  (OID, smart2-Vererbung, Structures, flache Attribute).
- C++-Roundtrip (A) semantisch vollständig für den MVP-Korpus
  (inklusive verlustfreiem Arc-Roundtrip).
- Java-Validator-Eigenheit: STANDARDOID-TIDs müssen 16 Zeichen haben
  (Testfixtures folgen dem).

## Testfälle

`pg_roundtrip_test` (create+import+export+re-import mit DB-Zustands-
Vergleich), CLI-Export-Roundtrip-Smoke, `run-cross-tests.sh` (B/C/D),
Oracle-Suite integriert.
