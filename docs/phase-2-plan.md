# Fase 2 – plan en stand, 23 december 2026

Specificatie: [blueprint/02_MIDI_Layers_Quantization.md](blueprint/02_MIDI_Layers_Quantization.md).

## Stappen

| Stap | Inhoud | Stand |
|---|---|---|
| 1 | Live volgen: tempo, tel, akkoord en vullende tijdlijn | Gebouwd en op de Mac bespeeld |
| 2 | Muzikale fasen met eigen tempo, starten met een pad, projectbestand versie 3 met migratie | Gebouwd; met een echt pad nog te proberen |
| 2b | Klik en één AudioUnit-instrument, live en bij terugluisteren (op verzoek vervroegd uit projectfase 3 en 4) | Gebouwd en op de Mac bespeeld met Pianoteq 7 |
| 3a | Loop per fase, lagen eroverheen opnemen, mute, solo, volume, projectbestand versie 4 | Gebouwd; op de Mac nog te bespelen |
| 3b | Afspelen via MIDI-uitgang, naar bijvoorbeeld MainStage | Na stap 3a |
| 4 | Quantisering met sterkte en raster, A/B met het origineel | Na stap 3 |
| 5 | Noten selecteren en beperkt bewerken; analyse over alle layers | Na stap 4 |

## Stap 1: gemeten

| Eis | Simulatie | Eigen opname |
|---|---|---|
| Tempo bekend binnen 8 tellen | Na 4 tellen | Na 4 tellen |
| 90% van de voorspelde tellen binnen 50 ms | 95–100% bij gelijkmatig, versnellend en vertragend spel | 94%, inclusief de bewuste vertraging |
| Hersteld binnen 4 tellen na een tempowissel | Gehaald | Zes tellen rond de vertraging lagen buiten 50 ms |
| Nieuw akkoord binnen 1 tel | Gehaald in minstens 12 van 13 wisselingen | Nog niet apart gemeten |
| Bij stilte daalt de confidence, tempo blijft staan | Gehaald | – |
| Wat vaststaat, verspringt niet | Gehaald | – |

**Eis van de producteigenaar, 23 december 2026:** ongeacht de notenlengte blijft het tempo gelijk; alleen echt vertragen of versnellen gaat mee.

Gemeten na die aanpassing:

| Situatie | Achteraf | Live, tellen binnen 50 ms |
|---|---|---|
| Willekeurige mix van zestienden tot hele noten en triolen, één tempo | 20 van 20 goed | 100% |
| Dezelfde mix, 12% vertragen in vier maten | 20 van 20 goed | 99% |
| Dezelfde mix, 15% versnellen in vier maten | 19 van 20 goed | 98% |
| Dezelfde mix, 25% vertragen in vier maten | 19 van 20 goed | 91% |
| Halftime / dubbel tempo, triolen en sextolen | Goed | 99% / 97% |

Eigen opnamen: `recording-4.flow` zakte eerst van 134 naar 99 BPM en blijft nu tussen 130 en 137. `recording-5.flow` sprong tussen 76, 153 en 108 en blijft nu tussen 145 en 157.

**Rustig tempo (24 december 2026):** het getal en de lijn tonen het tempo over ongeveer twee maten; de tellen zelf volgen de noten nog even precies. Live veranderde het getal gemiddeld 1,2 tot 3,3 BPM per seconde, nu minder dan 0,7. De lijn die tijdens het spelen al getekend is, verandert niet meer. Prijs daarvan: bij een snelle vertraging loopt het getal ongeveer twee maten achter.

Bekende beperkingen:
- Zonder aanslagen is er geen puls om te volgen; het tempo kan dan wegdrijven.
- In de tweede opname ligt de live maatstreep een tel verschoven, waardoor akkoordwissels vaak een tel te vroeg in de maat staan.
- Losse kwartnoten boven ongeveer 155 BPM kunnen als half tempo beginnen; **2×** herstelt dat.
- Bij voortdurend sterk rubato (±15% binnen 16 tellen) ligt minder dan de helft van de tellen binnen 50 ms.
- De maat begint op de eerste gespeelde tel, tenzij de eerste maten duidelijk anders klinken. Na 8 tellen ligt dat tijdens het spelen vast.
- Het blok van 16 maten telt vanaf maat 1 van de fase.

## Stap 2: datamodel

**Besluit van de producteigenaar, 23 december 2026:** het tempo hoort bij een muzikale fase, niet bij het hele project. Elke fase is vrij in tempo. Binnen een fase volgen extra lagen op een loop het tempo van de eerste laag.

In de code heet een muzikale fase `Part`, om verwarring met de projectfasen te voorkomen. In de app heet hij "Fase".

```
Project
 ├─ Part "Intro"      tempo-map, maatsoort, akkoorden en markers van laag 1
 │   ├─ Layer 1       bepaalt het tempo
 │   └─ Layer 2       volgt het tempo van laag 1
 └─ Part "Build-up"   eigen tempo-map
     └─ Layer 1
```

- Elke `Layer` houdt zijn originele events. `Interpretation` verhuist van het project naar de `Part`.
- Een loop herhaalt de fase met haar eigen tempo-map, dus ook met de vrijheid die daarin zit.
- Laag 1 verwijderen of opnieuw opnemen verandert het tempo nooit ongemerkt als er al andere lagen zijn; de app vraagt dat eerst.
- Een `Part` is later de basis voor een scene (projectfase 6).

**Gebouwd:** de opname blijft één geheel, met fasen als verdeling daarvan. Zo kun je achteraf splitsen, verschuiven en samenvoegen zonder iets te verliezen. `Layer` komt in stap 3, samen met overdub; tot dan is de opname laag 1.

**Een fase starten:** met een pad, de knop **Nieuwe fase** of return. De fase begint op de volgende maat. Een tik tot een halve tel te laat geldt voor de maat die net begon.

**Eis voor de audio-engine en MIDI-uitgang:** het gekozen pad of de gekozen toets mag daar nooit aankomen. Hoort bij de acceptatietest van die stap.

**Gemeten:** in `recording-3.flow` stonden de akkoordwissels een tel verschoven tegenover de maatstreep. Met fasen op 27,6 en 70,2 s vallen ze in de eerste fase op tel 1.

**Beperkingen:**
- Tijdens het spelen heeft een nieuwe fase nog geen eigen tempozoeker. Bij een grote tempowissel heeft het live volgen een paar tellen nodig. Na **Stop** krijgt elke fase haar eigen tempo.
- Een fase duurt minstens één seconde. In een fase met heel weinig aanslagen blijft het tempo onbekend.
- Bij MIDI-export krijgt een onvolledige laatste maat van een fase een eigen, kortere maatsoort, zodat de volgende fase op een maatstreep begint.
