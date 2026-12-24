# Oplevering fase 1 – stand 23 december 2026

**Fase 1 is gebouwd, maar nog niet afgerond.** Op 23 december 2026 is op verzoek van de producteigenaar alvast met fase 2 begonnen; de open punten hieronder blijven staan. De app bouwt en opent op macOS (Apple Silicon) en alle 33 tests slagen daar. Opname met een echt keyboard en import in Logic Pro zijn nog niet gecontroleerd. De bediening en de nieuwe vormgeving zijn alleen op Linux nagelopen.

## 1. Samenvatting
App met MIDI-opname, tempo-analyse, experimentele akkoord-, toonsoort-, frase- en sectieherkenning, handmatige correctie met undo/redo, projectbestanden en MIDI-export.

## 2. Modules
Alles is nieuw: `core/`, `storage/`, `app/`, `tests/`. Zie de README voor de indeling.

## 3. Beslissingen en aannames
Zie [architecture.md](architecture.md).

## 4. Acceptatiecriteria

| Criterium | Stand | Bewijs |
|---|---|---|
| Opname verliest of herschikt geen events | Kern getest, **hardware open** | 500.000 events tussen twee threads, ook met ThreadSanitizer |
| Herhaalde analyse geeft dezelfde output | Gehaald | Uitkomst is identiek, tolerantie nul, op dezelfde build |
| Tempo-map volgt versnelling en vertraging | Gehaald op simulaties, **eigen spel open** | Tel binnen 0,08 tel, tempo binnen 6%, sprong per tel onder 6% |
| Akkoord en toonsoort in verschillende toonsoorten | Gehaald | 12 akkoordtypen op 12 grondtonen, gebroken akkoorden in 4/4 en 6/8; I-IV-V-I en i-iv-V-i in 12 toonsoorten |
| Confidence of "onbekend" | Gehaald | Losse noten, kwinten, clusters en willekeurige timing |
| Grenzen handmatig corrigeerbaar | Gehaald | Correcties overleven heranalyse; in de app nagelopen |
| Export opent in Logic Pro met juist tempo | **Open** | Python-bibliotheek `mido` leest het bestand; timing binnen 0,7 ms |
| Tests voor conversie, tempo, lege en dichte input | Gehaald | 102 tests (met fase 2), waaronder property- en fuzztests |

Ook uitgevoerd: address- en undefined-behaviour-sanitizers, clang-tidy en een controle van de broncode met clang en libc++.

## 5. Nog door een mens te testen
1. ~~`scripts/build.sh` op de Mac: build en tests slagen, app opent.~~ Gehaald op 23 december 2026.
2. Keyboard kiezen, een minuut snel spelen met pedaal, Stop. *Deels gehaald op 23 december: 354 noten opgenomen met een MPK Mini Mk II; pedaal en snel spel nog niet.* Er staat geen melding over verloren events.
3. ~~Keyboard tijdens de opname loshalen en terugsteken. De opname gaat door.~~ Gehaald op 24 december 2026: na 8,3 seconden zonder keyboard ging de opname verder, met alle 150 noten compleet. Losgetrokken met een ingedrukte toets is alleen met een automatische test nagelopen.
4. Een stuk met duidelijke versnelling en vertraging spelen. De curve volgt; noteer waar niet. *Eerste resultaat: een bewuste vertraging rond maat 20 (van 88 naar 77 BPM) is correct gevonden.*
5. *Op verzoek van de producteigenaar uitgesteld.* Exporteren en in een **leeg** Logic-project openen, met tempo importeren. Noten vallen op de maatstrepen en het tempo wisselt op dezelfde plek als in FlowLive.

## Meting op echt spel

`tests/data/recording-1.flow`: 26 maten, 354 noten, gespeeld op een MPK Mini Mk II. De grondtonen per tel zijn uit de noten gelezen, verder niet door de speler opgegeven. Maat 6 is door de speler bevestigd. Drie tot vijf tellen zijn dubbelzinnig en tellen niet mee.

| | Eerste versie | Nu |
|---|---|---|
| Juiste grondtoon per tel | 74 van 99 | 98 van 101 |
| Vertraging rond maat 20 | Gevonden | Gevonden |

De verbetering is op deze opname gevonden.

`tests/data/recording-2.flow`: 1059 noten in ruim twee minuten rond 130 BPM, met een vastgehouden D en A boven een bewegende bas. Hiervoor zijn basnoten in de namen toegevoegd (D/C, D/F#). Het aantal tellen zonder akkoordnaam daalde van 26 naar 10 van de 291. De namen zijn niet door de speler bevestigd. Bekend: het tempo zakt in de analyse weg waar negen seconden lang een akkoord wordt aangehouden, en de maatstreep staat aan het begin een tel verkeerd.

## 6. Beperkingen en risico's
- **Half of dubbel tempo.** Langzame stukken (rond 50–60 BPM) worden vaak dubbel gelezen, losse kwartnoten rond 170 BPM half. ½× en 2× herstellen dit.
- **Sterk rubato** (rond ±25% binnen enkele maten) kan een halve tel verschuiven of als onbekend eindigen.
- **Eerste tel van de maat** is een zwakke hypothese; **Start bar on this beat** corrigeert.
- **Drempels** zijn afgesteld op simulaties. Opnamen van echt spel zijn nodig om ze te beoordelen.
- **Secties** zijn grof en gebaseerd op verandering in dichtheid, ligging, dynamiek en toonmateriaal.
- **Lange opnamen.** Een kwartier analyseert in ongeveer één seconde; rekentijd en geheugen groeien mee met de duur.
- **Geen autosave.** Dat hoort bij fase 3. FlowLive vraagt bij afsluiten wel om te bewaren.
- **Licentie.** Besluit van 23 december 2026: het hele project is voorlopig open source onder AGPLv3, net als JUCE. Een gesloten versie vraagt later een commerciële JUCE-licentie en toestemming van iedereen die code heeft bijgedragen.

## 7. Afwijkingen van de guardrails
- **CI** staat in `.github/workflows/ci.yml`: bouwen en testen op macOS, sanitizers en clang-tidy. De eerste run op GitHub moet nog slagen.
- **Prestaties op Apple Silicon** zijn nog niet apart gemeten; de tests draaien er in ongeveer zes seconden.
