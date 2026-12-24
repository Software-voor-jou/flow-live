# Fase 1 — MIDI & tempo proof of concept

## Doel
Bewijzen dat Flow vrij ingespeelde MIDI muzikaal kan vastleggen en omzetten naar een bruikbare tempo-map zonder timingexpressie plat te slaan. Verken daarnaast eerste akkoord-, toonsoort- en fraseherkenning.

## Functionaliteit
- Eenvoudige macOS-app met project- en transportbediening.
- MIDI-keyboard detecteren en events opnemen met hoge tijdresolutie.
- Event timestamps en tempo-/beat-analyse.
- Tempo-map met tempo-events en maat-/beatpositie.
- Experimentele analyse van akkoordhypothesen, mogelijke toonsoort en frase-/sectiegrenzen.
- Confidence/onzekerheid tonen; ambigu materiaal mag als “onbekend” worden weergegeven.
- Visuele tempo-curve en eenvoudige analysemarkers.
- Handmatige correctie van tempo-map en markers.
- Standard MIDI File-export met tempo-events en MIDI-track(s).

## Buiten scope
Audio, plug-in-hosting, sampler, scenes, automatische live-regie en uitgebreide arrangement-editor. Akkoord- en sectieanalyse is een technische verkenning, geen complete muziektheorie-engine.

## Architectuur
- JUCE/C++ voor MIDI-I/O en prototype.
- Losse `TempoAnalysis`-module.
- Losse experimentele `HarmonyAnalysis`-module.
- Domeinmodellen voor MIDI-event, beatpositie, tempo-event, tempo-map en analysemarker.
- Monotone kloktijd voor opname; muzikale beatpositie voor arrangement. Houd deze begrippen gescheiden.
- Analyse deterministisch maken waar mogelijk.

## Acceptatiecriteria
- MIDI-opname verliest of herschikt geen events.
- Herhaalde analyse van dezelfde input levert dezelfde output binnen gedocumenteerde toleranties.
- Tempo-map volgt duidelijke versnellingen en vertragingen zonder onverklaarde sprongen.
- Akkoord-/toonsoortanalyse getest met bekende MIDI-frases in verschillende toonsoorten.
- Analyse geeft confidence of “onbekend” terug.
- Frase-/sectiegrenzen zijn hypotheses en handmatig corrigeerbaar.
- MIDI-export opent in Logic Pro met tempoveranderingen op bedoelde posities.
- Tests dekken timingconversies, tempo-events, lege input en hoge eventdichtheid.

## Vooruitblik fase 2
Datamodellen moeten meerdere tracks/layers en niet-destructieve quantisering ondersteunen. Analyse moet later meerdere MIDI-layers kunnen combineren. Houd analysemodules vervangbaar.
