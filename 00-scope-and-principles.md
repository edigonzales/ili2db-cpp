# 00 – Scope und Entwicklungsprinzipien

## 1. Produktdefinition

`ili2db-cpp` ist eine C++17-Bibliothek mit CLI, welche ein kompiliertes INTERLIS-2-Modell in ein relationales Schema abbildet und XTF-Daten bidirektional zwischen dem INTERLIS-Objektraum und diesem Schema transferiert.

Die Anwendung ist funktional mit ausgewählten Verhaltensweisen von Java ili2db kompatibel, aber intern unabhängig aufgebaut.

## 2. Initial unterstützter Scope

### 2.1 Sprache und Transfer

MUST:

- INTERLIS 2.3 und 2.4.
- XTF 2.3 und 2.4.
- Klassen, Structures, Assoziationen, Rollen und Referenzen.
- Vererbung gemäss dem in dieser Spezifikation definierten Mapping-Profil.
- primitive und strukturierte Mehrfachwerte, soweit in der Feature-Matrix als MVP markiert.
- OIDs und Transfer-IDs.
- Topics, Baskets und Datasets für einen verlustfreien Import/Export.
- Standard-Geometrietypen inklusive Multi-Geometrien.
- 2D und 3D.
- EPSG-basierte CRS-Zuordnung.

### 2.2 Datenbanken

MUST:

- PostgreSQL mit PostGIS.
- GeoPackage auf SQLite.

SHOULD:

- PostgreSQL zuerst vollständig fertigstellen; GeoPackage erst danach auf denselben Kern setzen.

### 2.3 Operationen des ersten produktiven Profils

MUST:

- `create-schema`
- `import`
- `export`
- `inspect-model`
- `inspect-mapping`

Nicht im ersten produktiven Profil:

- `update`
- `replace`
- `delete`
- Datenbank→ILI-Modell-Rekonstruktion
- Schema-Migration zwischen Modellversionen

## 2.1 Laufzeit- und Entwicklungsmodell

- `ili2pg` ist ein **lokales natives CLI-Programm** für Linux, macOS und Windows. Es darf nicht voraussetzen, selbst in Docker zu laufen.
- PostgreSQL/PostGIS wird für Entwicklung, Integrationstests und Java↔C++-Conformance-Tests über eine im Repository gepinnte Docker-Compose-Definition bereitgestellt.
- Damit wird exakt die reale Trennung getestet: Host-Executable ↔ TCP ↔ PostGIS-Container.
- Reine Mapping-, Schema-IR- und Geometry-Codec-Unit-Tests bleiben DB-/Docker-frei.

## 3. Explizite Nicht-Ziele

Die folgenden Punkte dürfen die Architektur nicht unnötig verkomplizieren:

- INTERLIS 1 und ITF.
- ili2db-Validatorfunktionalität.
- Java-iom/iox-Kompatibilität auf API-Level.
- GUI.
- Oracle, SQL Server, MySQL/MariaDB, H2, FileGDB.
- vollständige Nachbildung aller historischen ili2db-Kommandozeilenoptionen.
- Spezialtransformationen, die primär aus historischer Schweizer Modellkonvention entstanden sind, z.B. Catalogue-/Multilingual-Coalescing, solange sie nicht für den definierten Referenzkorpus benötigt werden.
- vollständige Datenbank-Constraint-Abbildung aller INTERLIS-Constraints. INTERLIS-Validierung gehört nicht in dieses Projekt.

## 4. Kompatibilitätsdefinition

### 4.1 Java ili2db ist Verhaltens-Oracle, nicht Architekturvorlage

Für unterstützte Features wird Kompatibilität anhand beobachtbarer Ergebnisse beurteilt:

- Tabellen und Spalten bilden dieselbe fachliche Information ab.
- relevante `T_ILI2DB_*`-Metadaten sind kompatibel.
- Java kann von C++ erzeugte Daten für den unterstützten Profile lesen/exportieren oder umgekehrt.
- XTF-Roundtrips sind semantisch äquivalent.

Nicht erforderlich:

- identische Java-Klassenstruktur.
- identische interne Zwischenschritte.
- byte-identisches DDL.
- byte-identisches XTF.
- Reproduktion interner historischer Hilfsklassen wie `ViewableWrapper`, `StructAttrPath` oder `TrafoConfig`.

### 4.2 Mapping-Profil statt „alles was ili2db kann“

MUST:

- Ein Mapping-Profil besitzt eine stabile Kennung, z.B. `ili2db-smart2-v1`.
- Das Profil definiert Vererbung, Namensbildung, Systemspalten, Structure-Storage, Collection-Storage, Geometrie und Metadaten.
- Ein bestehendes DB-Schema darf nur exportiert werden, wenn sein Mapping eindeutig als unterstützt erkannt wurde.
- Unbekannte oder nicht unterstützte Trafo-Konfigurationen führen zu einem verständlichen Fehler statt zu heuristischem Raten.

Der erste Profile soll **smart2-kompatible Vererbung** implementieren. `smart1` und historische Off-/Sonderkonfigurationen werden erst ergänzt, nachdem smart2 vollständig bidirektional funktioniert.

## 5. Upstream- und Downstream-Regeln

### 5.1 `ilic-fork`

MUST:

- `ili2db-cpp` benutzt die bestehende öffentliche `ilic::ModelCompilation`/`MetaModelStore`-Welt.
- Der neue `ModelView` liegt initial in `ili2db-cpp`.
- Bestehende öffentliche ilic-Member und WASM-ABI werden nicht für ili2db umgebaut.

SHOULD:

- Änderungen an `ilic-fork` nur, wenn eine fachlich notwendige Information nachweislich nicht im kompilierten Modell vorhanden ist.
- Änderungen additiv gestalten.

### 5.2 `iox-cpp`

MUST:

- bestehende Event-, IOM-, Reader-/Writer- und `IlicModelIndex`-APIs bleiben verwendbar.
- keine DB-spezifische Logik in `iox-cpp` einbauen.

SHOULD:

- für DB→XTF zunächst ein lokaler WKB→IOM-Decoder in `ili2db-cpp` implementiert werden.
- erst nach Stabilisierung darf dieser als additive API nach `iox-cpp` extrahiert werden.

### 5.3 Downstreams

`interlis-language-tools` und `duckdb-interlis` sind unveränderte Downstreams. Kein Implementierungsschritt darf voraussetzen, dass dort Code angepasst wird.

## 6. Architekturprinzipien

### 6.1 Pure mapping first

MUST:

- Der Mapping-Planner darf keine DB-Verbindung öffnen.
- Der Mapping-Planner darf kein XTF lesen.
- Derselbe Modellinput plus dieselben Optionen liefern deterministisch denselben `RelationalModel`.
- Mapping-Ergebnisse müssen kanonisch serialisierbar sein, damit Golden-Tests möglich sind.

### 6.2 Eine Mapping-Wahrheit

MUST NOT:

- Importer entscheidet eigenständig, welche Tabelle zu einer Klasse gehört.
- Exporter rekonstruiert Vererbung anhand von Namensheuristiken.
- DDL-Generator leitet Secondary Tables nochmals aus dem Metamodell ab.

Alle drei verwenden den `RelationalModel` bzw. ein aus DB-Metadaten rekonstruiertes äquivalentes `MappingCatalog`.

### 6.3 Kein generisches ORM

Die DB-Schicht ist bewusst klein. Sie abstrahiert:

- Connection,
- Transaction,
- Prepared Statement,
- gebundene Werte,
- Row Cursor.

Sie abstrahiert **nicht** SQL-Semantik oder DB-Fähigkeiten bis zur Unkenntlichkeit.

### 6.4 Fail closed

Bei unbekannten INTERLIS-Konstrukten oder nicht unterstützten Mapping-Konfigurationen:

- kein stilles Weglassen,
- kein Speichern als JSON als generischer Notausgang,
- kein Export mit Datenverlust.

Stattdessen: strukturierter `UnsupportedFeature`-Fehler mit Modell-/Klassen-/Attributkontext.

## 7. C++-Grundsätze

MUST:

- C++17, damit der Stack mit `ilic-fork`, `iox-cpp` und bestehenden Consumern kompatibel bleibt.
- RAII für DB-Ressourcen und Transaktionen.
- `std::unique_ptr` für Ownership, `std::shared_ptr` nur bei echtem gemeinsamem Lifetime-Bedarf.
- Mapping-IR verwendet IDs/Werte statt besitzender Rohpointer.
- keine globalen mutablen Registries.
- keine Exceptions über C-ABI-Grenzen; innerhalb der C++-Bibliothek sind typisierte Exceptions zulässig.

SHOULD:

- Value Types `final` oder einfache `struct`s.
- `const` für Mapping-/Model-Queries.
- öffentliche Header klein halten.
- Backend-spezifische Header nicht in Core-Header ziehen.

## 8. Definition von „funktionierender Zwischenstand“

Jede Phase in `06-implementation-phases.md` endet mit:

1. einem ausführbaren CLI-Verhalten oder einer nutzbaren Bibliotheks-API,
2. Unit- und Integrations-Tests,
3. mindestens einem Golden-/Contract-Test,
4. Dokumentation des unterstützten Featuresets,
5. keiner roten Testgruppe aus früheren Phasen.

Eine Phase ist nicht „fertig“, wenn nur Klassen angelegt wurden.

## 9. Risikoeinschätzung und Aufwandsrahmen

Die ursprüngliche Machbarkeitseinschätzung bleibt gültig:

| Bereich | Risiko |
|---|---|
| ilic Model Access | niedrig |
| XTF I/O | niedrig |
| Schema IR / DDL | niedrig |
| PostgreSQL Backend | niedrig |
| GeoPackage Backend | niedrig–mittel |
| Basis-Mapping | mittel |
| Vererbung | mittel–hoch |
| Associations/Roles/References | hoch |
| Structures + BAG/LIST | hoch |
| bidirektionaler Mapping-Roundtrip | hoch |
| kompletter historischer ili2db-Options-Long-Tail | sehr hoch und nicht Ziel des MVP |

Der grösste Projektfehler wäre, zuerst einen einfachen Mapper für 80 % zu bauen und anschliessend jahrelang Sonderfälle anzuhängen. Deshalb investiert Phase 1–4 bewusst stark in Modell- und Mapping-IR.

Grobe Grössenordnung für eine sehr starke, mit INTERLIS vertraute Einzelperson:

- Proof-of-Concept Modell→Schema→PostgreSQL-Import: etwa 1–2 Monate.
- sinnvoller MVP mit PostgreSQL + GeoPackage und Import/Export: etwa 3–4 Monate, wenn Mappingumfang reduziert bleibt.
- produktionsreifer INTERLIS-2-Stack mit den in dieser Spezifikation vorgesehenen wichtigen Mappingfällen: eher 5–7 Monate.
- sehr hohe Kompatibilität mit dem historischen ili2db-Long-Tail: zusätzlich mehrere Personenmonate und bewusst nicht Bestandteil des ersten Ziels.

Diese Angaben sind Planungsgrössen, keine Release-Termine. Die Phasen werden über Exit-Kriterien, nicht über Zeitvorgaben abgeschlossen.
