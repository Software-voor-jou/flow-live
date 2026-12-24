# Fase 3 — Audio-engine & mixer

## Doel
Een zelfstandige audiofundering waarmee Flow audio kan afspelen en opnemen, en MIDI/audio via één transport en mixer kan beheren.

## Functionaliteit
- Audio-device selectie, sample rate en bufferinstellingen.
- Audio opnemen en afspelen.
- Audio-clips op een tijdlijn.
- Basis mixer: channel strips, gain, pan, mute, solo en master.
- Eenvoudige buses en sends.
- Transport en tempo-map voor MIDI en audio.
- Keuze voor de klok: vaste tempo-map of het live tempo uit fase 2.
- Projectsave, autosave en herstelbasis.

## Architectuur
- JUCE audio-device layer en realtime audio graph.
- Audio callback doet uitsluitend begrensde realtime-veilige verwerking.
- Audio graph wordt buiten de callback opgebouwd en veilig gepubliceerd.
- Vooraf gealloceerde buffers en expliciete latency-compensatie.
- Houd audio-tijd, samplepositie en muzikale beatpositie afzonderlijk.
- Mixer-routing als expliciete graph; detecteer cyclische routing.
- Een live klok past het tempo geleidelijk aan, zonder sprongen in de afspeelpositie. Bij lage confidence houdt hij het laatste betrouwbare tempo aan.

## Acceptatiecriteria
- Opnemen en afspelen werkt op afgesproken macOS-audioapparaten.
- Geen hoorbare drop-outs tijdens afgesproken stresstest.
- Geen allocaties, locks of I/O in audio callback.
- MIDI en audio blijven synchroon bij tempoveranderingen.
- Met de live klok loopt de afspeelpositie nooit terug en springt hij niet, ook niet als de speler stopt.
- Buffer/sample-rate wisselen veroorzaakt geen projectcorruptie.
- Autosave/herstel getest op geforceerd afsluiten.

## Vooruitblik fase 4
De mixer biedt insert- en instrument-slots. Ontwerp plug-in-hosting als aparte module; laat plug-ins de kern van de audio graph niet domineren.
