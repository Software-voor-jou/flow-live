# Fase 7 — Logic-integratie & product-hardening

## Doel
Flow betrouwbaar maken voor dagelijks creatief gebruik en de samenwerking met Logic Pro afronden.

## Functionaliteit
- MIDI-export met tracks, tempo-events, maatsoort en relevante metadata.
- MIDI-import waar haalbaar, met duidelijke omgang met niet-ondersteunde metadata.
- Audio/stem-export met sample rate, bit depth en renderinstellingen.
- Projectvalidatie, versie-migraties, autosave en crash recovery.
- Performance- en compatibiliteitstests op afgesproken Apple Silicon Macs.
- Gebruikersdocumentatie, onboarding en diagnostische export.
- Release-, signing- en distributieproces.

## Architectuur
- Formeel projectformaat met schema-versies en migraties.
- Exportpipeline los van interne projectrepresentatie.
- Reproduceerbare renders waar technisch mogelijk; documenteer uitzonderingen door plug-ins.
- Crashrapportage privacybewust en opt-in.
- CI bouwt, test en valideert release-artifacts.

## Acceptatiecriteria
- MIDI-export getest met representatieve Logic-projecten.
- Audio-export heeft gecontroleerde duur, startpositie, sample rate en kanaalindeling.
- Oude projectversies migreren of geven een veilige, begrijpelijke fout.
- Crash recovery herstelt laatst opgeslagen staat zonder stil dataverlies.
- Releasebuild doorstaat regressie-, stress- en performance-tests.
- Installatie, updates en verwijderen zijn gedocumenteerd.

## Vooruitblik na fase 7
Na gebruikerstests bepalen welke verdieping het meeste waarde levert: geavanceerde editing, arrangement, performancefeatures, samenwerking of verdere AI-muzikale assistentie.
