# Architectuur fase 1

```
MIDI-thread ──► MidiRecorder ──► Project (events, onveranderlijk)
                (lock-free)          │
                                     ▼
                 TempoAnalysis ─► beats ─► HarmonyAnalysis      analyse-thread
                 StructureAnalysis                              (nooit de MIDI-thread)
                                     │
                                     ▼
                 Interpretation (tempo-map, markers, toonsoort) ◄── correcties, undo/redo
                                     │
                          TimelineView · MidiFileExport · ProjectFile
```

## Live volgen (fase 2)

`LiveTracker` gebruikt hetzelfde rekenmodel als `TempoAnalysis` (`BeatModel`), maar alleen met wat al gespeeld is. Hij werkt in vaste stappen van 100 ms muziektijd, zodat dezelfde events altijd hetzelfde resultaat geven. Beats ouder dan 3,5 tel staan vast; nieuwe sluiten daar vloeiend op aan. Hij draait op de analyse-thread en levert een `LiveState`. Latere fasen gebruiken alleen dat contract.

## Het tempo vasthouden

Binnen een fase is het begintempo het raster. De speler ademt daaromheen; halftime, dubbel tempo, triolen en lange akkoorden zijn andere notenlengtes, geen ander tempo. `HomeTempo` onthoudt dat tempo en volgt alleen kleine, geleidelijke stappen. Zo gaat een echte vertraging of versnelling wel mee.

- Live: vanaf het moment dat het tempo zeker is. Bij een nieuwe fase laat `allowNewTempo` het acht tellen los.
- Achteraf: eerst wordt de fase gevolgd alsof het live is, daarna opnieuw doorzocht met het gevonden tempo. De vrije zoektocht wint alleen als de noten echt niet op het raster passen én hij in hetzelfde tempo opent.
- Een fase met weinig noten die trager lijkt dan de vorige, houdt het tempo van de vorige fase als dat past.

## Muzikale fasen

Een `Project` is één opname, verdeeld in `Part`s (in de app: fasen). Elke fase heeft een eigen `Interpretation`, dus een eigen tempo, maatsoort en maattelling. De opname zelf wordt niet geknipt; daardoor kun je een grens later nog verschuiven of weghalen. `analyseParts` analyseert elke fase apart, en maat 1 ligt op het begin van de fase.

Tijdens het spelen loopt één `LiveTracker` door; `LiveParts` begint alleen de maattelling opnieuw. `PadTrigger` herkent het gekozen pad. Dat mag ook een gewone toets zijn, na een extra bevestiging. **Vaste regel:** alles wat dit pad of deze toets stuurt, wordt direct bij binnenkomst in `MidiGate` tegengehouden. Het komt dus niet in de opname, niet in de analyse en later ook niet in de audio-engine of MIDI-uitgang.

## Geluid en klik

`SoundRenderer` maakt het geluid: één instrument (een AudioUnit of de ingebouwde piano) en een klik. Hij kent geen geluidskaart, instellingen of bestanden, zodat `flow_audio_tests` elke sample kan controleren. `AudioEngine` kiest het instrument en de uitgang. Dit is een klein, vervroegd deel van projectfase 3 en 4, om het tempo te kunnen beoordelen; mixer, opname van audio en meerdere instrumenten horen daar nog steeds.

- Live noten komen uit `MidiGate`, ná het tegenhouden van het pad. De padtoets klinkt dus nooit; een test bewaakt dat.
- `clicksFor` maakt de kliks van een opname uit de tempo-map van elke fase. `LiveClick` plant alleen de eerstvolgende tel, op dezelfde klok als de MIDI-tijden.
- Een AudioUnit draait in hetzelfde proces. Crasht hij tijdens het laden, dan start FlowLive de volgende keer met de ingebouwde piano.

## Loops en lagen

De opname is laag 1 van elke fase. Een `Layer` is wat je over de loop van een fase speelt. Hij bewaart alle events precies zoals gespeeld, door alle rondes heen, plus de loop van dat moment. `notesOf` vouwt ze terug op de fase. Een andere looplengte of tempocorrectie raakt de opname dus nooit.

- `loopOf`: hele maten vanaf maat 1, tot waar de fase is gespeeld. Een losse slotnoot op de eerste tel erna telt niet als extra maat. De grens ligt een achtste tel vóór de maatstreep, zodat een iets te vroege noot niet wegvalt.
- `playbackOfLoop` en `playbackOfTake` maken een kant-en-klare lijst events voor de audio-thread, met mute, solo en volume verwerkt. Het pedaal zit al in de nootlengtes, zodat het pedaal van de ene laag de andere niet vasthoudt.
- `analyseParts` krijgt alleen de noten van de opname. Een laag kan het tempo dus niet veranderen.
- Tijdens het opnemen herhaalt de loop al wat klaar is: `makeLayerSoFar` laat noten weg die nog worden vastgehouden, en `extend` voegt de rest toe zonder klinkende noten af te breken.
- `SoundRenderer::loopBeganNs` geeft het begin van ronde 0 op de klok van het keyboard. Daarmee krijgt elke gespeelde noot haar plaats in de loop.

Elke laag heeft een eigen instrument. `voiceFor` bepaalt welk: het geluid van de laag, en het hoeveelste exemplaar daarvan in deze fase. Fasen klinken niet tegelijk en delen daarom instrumenten. `AudioEngine::assign` laadt wat nodig is in een van acht plekken van `SoundRenderer`. Zolang een plek leeg is, klinkt de laag door het instrument van laag 1. Noten die dan al klinken, eindigen waar ze begonnen. Een toets van het keyboard gaat ook altijd omhoog in het instrument waarin hij omlaag ging.

**Afwijking van de guardrails:** de audio-thread gebruikt nog een korte spinlock om van muziek of instrument te wisselen, en JUCE's `MidiMessageCollector` met een lock voor de noten van het keyboard. Beide worden alleen heel kort vastgehouden. In projectfase 3 worden ze vervangen door wachtrijen zonder lock.

## Beslissingen

1. **Twee tijdtypen.** `PerformanceTime` (kloktijd in ns) en `BeatPosition` (tellen) zijn niet in elkaar om te zetten zonder `TempoMap`. Verwisselen is daardoor een compileerfout.
2. **Opname is onveranderlijk.** Alle analyse en correctie zit in `Interpretation`. Undo kopieert alleen dat deel.
3. **Markers staan vast op kloktijd.** Een tempocorrectie verplaatst een akkoord niet weg van zijn noten. Fase 2 vraagt koppeling aan muzikale tijd; de positie is via de tempo-map al af te leiden.
4. **Tempo-map = kloktijd per tel.** Constant tempo tussen twee tellen, precies zoals een MIDI-bestand het opslaat.
5. **Tempo-analyse in twee stappen.** Eerst zoekt dynamisch programmeren de meest waarschijnlijke reeks tellen. Daarna worden die vloeiend op de noten gelegd: een ritardando komt in de tempo-map, kleine timingverschillen blijven zichtbaar als afwijking daarvan.
6. **HarmonyAnalysis krijgt alleen een raster**: kloktijden en welke daarvan een maat beginnen. TempoAnalysis kent de module niet. Beide zijn los te vervangen.
7. **Correcties winnen.** Een aangepaste tempo-map wordt niet overschreven, eigen markers verdringen detecties binnen 250 ms en verwijderde markers komen niet terug.
8. **Interface los van de taal.** De broncode is Engels. `assets/nl.txt` bevat de Nederlandse teksten; een test bewaakt dat er geen ontbreekt.
9. **Geen testframework.** Een kleine eigen testrunner voorkomt een extra dependency. JUCE is de enige dependency en is op commit vastgezet.

## Aannames

- Maatsoorten 2/4 tot en met 7/4 en 6/8. Een tel is wat je voelt: in 6/8 een gepunteerde kwart, dus twee tellen per maat. De analyse zoekt daar in drieën. In een MIDI-bestand staat het tempo altijd per kwart, dus daar 1,5 keer zo hoog.
- Eén take per project en één MIDI-ingang tegelijk. Een nieuwe opname is altijd een nieuw project. Tijd nul is de eerste noot; pedaal- en regelaarstanden van daarvoor staan op nul.
- MIDI-clock en active sensing worden genegeerd. SysEx wordt niet opgenomen, maar wel geteld en gemeld.
- Bij te weinig zekerheid geldt een neutraal raster van 120 BPM met de melding "unknown".
