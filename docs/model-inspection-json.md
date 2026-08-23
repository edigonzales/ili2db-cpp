# Canonisches JSON von `inspect-model`

Status: **normativ für den Golden-Test-Vertrag**  
Stand: 2026-08-23  
Phase: 1

## 1. Zweck

`ili2pg inspect-model --model A.ili --format json` (analog `ili2gpkg`,
`ili2db`) schreibt eine kanonische JSON-Beschreibung der kompilierten
INTERLIS-Modelle nach stdout. Für jedes Modell des Phase-1-Korpus
(`test/cases/`) ist die Ausgabe als reviewed Golden-File
`expected-model.json` gespeichert und wird byte-identisch verglichen.

Der Vertrag gilt für **Tests und CLI-Ausgabe**, nicht als binäre ABI
(`08-class-and-api-specification.md` §66). Er enthält keine Pointer, keine
Adressen, keine Build-Pfade; die Objektreihenfolge ist deterministisch
(Modelle/Topics/Klassen sortiert nach FQN; Properties in normativer
Transferreihenfolge).

## 2. Aufbau

```text
{
  "format": "ili2db-inspect-model",
  "formatVersion": 1,
  "models": [ ModelEntry ]
}
```

ModelEntry: `name`, `iliVersion` ("2.3"/"2.4"), `topics: [TopicEntry]`,
`classes: [ClassEntry]` (Klassen ausserhalb von Topics).

TopicEntry: `name`, `qualifiedName`, `classes: [ClassEntry]`.

ClassEntry: `id` (== `qualifiedName`), `name`, `kind`
(`class`|`structure`|`association`|`view`), `abstract`, `final`, `generic`,
`baseClass` (FQN|null), `directSubclasses: [FQN]`, `oid`
(`{domain, uuid}`|null), `noOid`, `properties: [PropertyEntry]`.

PropertyEntry: `id` (== Klassen-FQN + "." + Name), `name`, `kind`
(`attribute`|`role`), `transient`, `mandatory`, `multiplicity`
(`{min, max|null}`), `type` (siehe unten).

## 3. Typ-JSON

- scalar: `{"kind":"scalar","scalarKind":…,"maxLength":n|null,
  "minInteger":n|null,"maxInteger":n|null,"precision":n|null,"scale":n|null,
  "domain":FQN|null,"interlisTypeName":…}`
  - `scalarKind`: `boolean|integer|decimal|double|text|formatted|
    enumeration|uuid|xml|binary|unknown`
- geometry: `{"kind":"geometry","geometryKind":…,"dimension":2|3,
  "coordinateDomain":FQN|null,"maxOverlap":n|null,"hasArcs":bool,
  "hasCustomLineForms":bool,"hasLineAttributes":bool}`
  - `geometryKind`: `coord|multiCoord|polyline|directedPolyline|
    multiPolyline|surface|area|multiSurface|multiArea`
- reference: `{"kind":"reference","external":bool,"embedded":bool,
  "ordered":bool,"strongness":"association"|"aggregation"|"composition",
  "targetClasses":[FQN]}`
- structure: `{"kind":"structure","structureClass":FQN}`
- collection: `{"kind":"collection","ordered":bool,"multiplicity":{…},
  "elementType":<type>}`

## 4. Semantik-Hinweise (gepinnte Baseline)

- INTERLIS-2-Attribut-Multiplicity: ohne `MANDATORY` 0..1, mit `MANDATORY`
  1..1 (INTERLIS-Standard); BAG/LIST über ihre Kardinalität.
- `domain` ist für Inline-Typen `null`; Inline-Enumerationen erhalten die
  stabile synthetische Id `<PropertyFqn>:TYPE`.
- OIDs sind in diesem Compiler Topic-Eigenschaften (`OID AS <pfad>`);
  Klassen in Topics ohne OID-Deklaration haben keine OID (kein implizites
  `STANDARDOID`-Default der gepinnten Baseline).
- Das implizite INTERLIS-Basismodell wird in der Inspektion ausgeblendet.
- Properties erscheinen pro Klasse in normativer Transferreihenfolge
  (Wurzel → Blatt, dedupliziert über EXTENDED-Deklarationen); transiente
  Properties sind mit `transient:true` markiert (nicht transferrelevant).
- Transferorder und Lightweight-Association-Heuristik sind an
  `iox-cpp` (`IlicModelIndex`) ausgerichtet.
