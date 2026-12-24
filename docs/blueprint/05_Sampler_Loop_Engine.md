# Fase 5 — Sampler & loop-engine

## Doel
Eigen samples en loops inzetten als volwaardige muzikale bronnen, passend bij de dynamische tempo-map en harmonische context.

## Functionaliteit
- Import van WAV/AIFF; FLAC indien ondersteund door gekozen codecstack.
- One-shots en loops.
- Basis sampler: start/eindpunt, pitch, gain, reverse en loop.
- Slicing op transient of handmatig ingestelde markers.
- Loop synchroniseren met tempo-map, of met de live klok terwijl je speelt.
- Metadata: root note, toonsoort (indien bekend), tempo, maatsoort en tags.
- Metadata kan handmatig, uit bestandsinformatie of via analyse worden bepaald; herkomst en confidence blijven zichtbaar.
- Loops/samples filteren en voorstellen op basis van actuele toonsoort en akkoordcontext.
- Optionele pitch-shift; origineel asset blijft onaangetast.
- Time-stretching als afzonderlijk testbaar DSP-onderdeel.
- Lokale samplebibliotheek per project.

## Architectuur
- Sample-assetmetadata gescheiden van audiobuffers.
- Decoding en bestandstoegang buiten realtime callback.
- Audio vooraf laden of streamen via realtime-veilige bufferstrategie.
- Time-stretch-engine als vervangbare DSP-module.
- Loop scheduling gebruikt dezelfde beat/phase-referentie als MIDI.
- Harmonische matching is een aparte service.

## Acceptatiecriteria
- Import, opslaan en herladen behoudt sampleverwijzingen en markers.
- One-shots en loops starten op bedoelde muzikale positie.
- Loops blijven synchroon bij gecontroleerde tempoverandering.
- Een loop volgt een live versnelling en vertraging uit de testset van fase 2 zonder hoorbare klikken of sprongen.
- Voorstellen volgen het live akkoord; bij “onbekend” verandert er niets vanzelf.
- Samples met bekende toonsoort/root note kunnen correct worden gefilterd of getransponeerd.
- Onbekende/onzekere metadata wordt duidelijk gemarkeerd; Flow verzint geen toonsoort.
- Pitch-shift en time-stretch zijn afzonderlijk instelbaar en niet-destructief.
- Geen disk-I/O of decoderwerk in audio callback.
- Time-stretchkwaliteit en CPU-belasting zijn meetbaar en gedocumenteerd.

## Vooruitblik fase 6
Loops, MIDI-clips en audiofragmenten worden herbruikbare scene-elementen die op muzikale grenzen starten. Flow Intelligence gebruikt akkoord-, toonsoort- en sectiecontext voor passende build-up-materialen.
