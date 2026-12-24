# Projectformaat `.flow`, schemaversie 4

UTF-8 JSON. Tijden zijn gehele nanoseconden sinds het begin van de opname; nieuwe opnamen beginnen bij de eerste noot.

| Veld | Inhoud |
|---|---|
| `format` | Altijd `flow-project`. |
| `schemaVersion` | `4`. Hogere versies worden geweigerd met een melding. |
| `events` | Lijst van `[tijd, status, data1, data2]` in opnamevolgorde; `data2` ontbreekt bij berichten van twee bytes. |
| `parts` | De fasen, op volgorde en minstens één. Elk met de velden hieronder. |

Per fase:

| Veld | Inhoud |
|---|---|
| `name` | Leeg zolang je geen naam geeft; de app toont dan het nummer. |
| `startNs` | Begin van de fase. Een noot hoort bij de fase waarin hij begint. |
| `tempo` | `firstBeat`, `meterNumerator`, `meterDenominator`, `beatTimesNs` (kloktijd per tel), `known`, `userEdited`, `confidence`, `beatConfidence`. |
| `markers` | `kind` (`chord`, `phrase`, `section`), `timeNs`, `label`, `confidence`, `user`. Een leeg akkoordlabel betekent onbekend. |
| `dismissed` | Verwijderde detecties die niet mogen terugkomen: `kind`, `timeNs`. |
| `keys` | Toonsoorthypothesen, beste eerst: `name`, `confidence`. |
| `userKey` | Gekozen toonsoort, of leeg. |
| `mix` | Van de opname zelf, laag 1: `muted`, `solo`, `volume` (0 tot 1). |
| `layerName` | Naam van laag 1, of leeg. Mag ontbreken in oudere bestanden van versie 4. |
| `loopBars` | Gekozen aantal maten van de loop; `0` volgt wat er gespeeld is. |
| `layers` | Laag 2 en hoger, met de velden hieronder. |

Per laag: `name`, `muted`, `solo`, `volume`, `loopStartNs` en `loopNs` (de loop tijdens het opnemen) `soundId`, `soundState` (het instrument en zijn instellingen in base64; beide leeg is zelfde als laag 1, en ze mogen ontbreken in oudere bestanden van versie 4) en `events`. De events staan er zoals gespeeld, door alle rondes heen: ronde n begon op `loopStartNs + n × loopNs`.

Een bestand wordt eerst volledig gecontroleerd; pas daarna vervangt het het open project. Opslaan gaat via een tijdelijk bestand.
Wijzigt het schema, dan hoort daar een hoger versienummer, een migratie en een test met een oud bestand bij.

## Versies

- **1:** `tempo.beatsPerBar` in plaats van teller en noemer, altijd kwarten. Wordt bij openen omgezet; bewaren schrijft de nieuwste versie.
- **2:** maatsoort met teller en noemer, voor 6/8. De velden per fase stonden los in het bestand. Wordt bij openen een project met één fase.
- **3:** fasen, elk met eigen tempo, maatsoort, akkoorden en toonsoort.
- **4:** lagen, mix en looplengte per fase. Een bestand van versie 3 opent zonder lagen.
