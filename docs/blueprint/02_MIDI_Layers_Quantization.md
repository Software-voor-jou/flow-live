# Fase 2 — MIDI-layers & expressieve quantisering

## Doel
Een muzikale werkomgeving met meerdere onafhankelijke MIDI-layers en controle over timingcorrectie.

## Functionaliteit
- Een project bestaat uit muzikale fasen (intro, build-up, enzovoort), elk met een eigen, vrij tempo.
- Meerdere MIDI-tracks/layers per fase. De eerste laag bepaalt het tempo; volgende lagen op een loop volgen dat.
- Opnemen, afspelen, mute, solo, loop en basisvolume per layer.
- MIDI-events selecteren en beperkt bewerken.
- Niet-destructieve quantisering met instelbare sterkte en raster.
- Originele timing bewaren en A/B-vergelijking.
- Tempo-map blijft leidend voor muzikale positie.
- Analyse over meerdere layers: akkoordverloop en mogelijke toonsoort met tijdsgebonden confidence.
- Akkoordnamen en frase-/sectiemarkers weergeven en handmatig corrigeren.
- Live volgen tijdens het spelen: tempo, tel binnen de maat en huidig akkoord in beeld, elk met confidence of “onbekend”.
- De hele tijdlijn vult zich tijdens het spelen: noten, tempolijn, maatstrepen, akkoorden en frases groeien mee, in dezelfde weergave als na de opname. Het nieuwste stuk is zichtbaar voorlopig en mag nog verschuiven.

## Architectuur
- Scheid `MidiClip`, `MidiTrack`, `MidiEvent` en `TempoMap`.
- Bewaar originele eventtijd plus afgeleide/gecorrigeerde positie.
- Quantisering is een transformatie/view, geen overschrijving van brondata.
- Playback plant MIDI-events tegen gedeelde transportklok.
- Stabiele project-ID's en versieerbare opslag.
- Analyse-output blijft losgekoppeld van MIDI-opslag via expliciete datacontracten.
- `LiveTracker` als losse module naast `TempoAnalysis`: gebruikt alleen wat al gespeeld is en voorspelt de volgende tel. Draait buiten de MIDI-thread.
- Live resultaat is een expliciet contract: tempo, voorspelde tel, maatpositie, akkoordhypothese en confidence per onderdeel. Latere fasen gebruiken dit contract, niet de module zelf.
- Na het stoppen vervangt de nauwkeurigere analyse achteraf het live resultaat; gebruikerscorrecties gaan voor.

## Acceptatiecriteria
- Meerdere MIDI-layers spelen gelijktijdig.
- Een tempowijziging in de ene muzikale fase verandert andere fasen niet; een extra laag verandert het tempo van zijn fase niet.
- Mute/solo/loop gedragen zich voorspelbaar.
- Quantisering op nul herstelt exact originele timing.
- Tempo-mapwijzigingen verplaatsen muzikale events correct.
- Akkoordlabels en markers blijven gekoppeld aan muzikale tijd.
- Handmatige correcties blijven na opslaan/heropenen behouden.
- Opslaan/heropenen behoudt tracks, events, tempo-map en quantisatie-instellingen.
- Stress-test met grote aantallen MIDI-events blijft stabiel.
- Live volgen, gemeten op een vaste testset van simulaties en echte opnamen (startwaarden, bij te stellen na de eerste metingen):
  - bij een duidelijke puls is het tempo binnen 8 tellen bekend;
  - de voorspelde tel ligt bij gelijkmatig spel in 90% van de gevallen binnen 50 ms van de gespeelde tel;
  - na een duidelijke versnelling of vertraging klopt de voorspelling binnen 4 tellen weer;
  - een nieuw akkoord staat binnen 1 tel in beeld;
  - bij een stilte of onduidelijk spel daalt de confidence en springt het tempo niet.
- De tijdlijn loopt vloeiend mee, ook bij een lange opname. Alleen het voorlopige stuk verandert nog; wat vaststaat, verspringt niet tijdens het spelen.
- Dezelfde events in dezelfde volgorde geven hetzelfde live resultaat.

## Vooruitblik fase 3
Introduceer een transport- en mixercontract dat ook audio ondersteunt en dat het live tempo als klok kan gebruiken. Analyse-uitvoer moet later context bieden voor samplekeuze en harmonische loopselectie.
