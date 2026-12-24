# Flow — projectfasen en ontwikkelblauwdruk

**Product:** zelfstandige macOS-muziekomgeving voor organisch musiceren, componeren en live performance.

## Productvisie
Flow volgt de muzikant in plaats van de muzikant in een vast grid te dwingen. Het systeem analyseert vrij ingespeelde MIDI, bouwt een dynamische tempo-map op, herkent waar mogelijk akkoorden, toonsoort en muzikale secties, en laat audio, samples, plug-ins en scenes muzikaal aansluiten.

Logic Pro is een integratie- en exportbestemming, geen runtime-afhankelijkheid.

## De zeven fasen
1. **MIDI & tempo proof of concept** — vrij inspelen, tempo-map en eerste akkoord-/toonsoort-/fraseherkenning.
2. **MIDI-layers & quantisering** — meerdere lagen, expressiebehoudende quantisering, analyse over meerdere partijen en live volgen van tempo en akkoorden.
3. **Audio-engine & mixer** — audio afspelen/opnemen, routing, mixer en stabiel transport.
4. **Plug-in hosting** — Audio Units en, na technische/licentievalidatie, VST3 hosten.
5. **Sampler & loop-engine** — samples, loops, slicing, time-stretching en toonsoortbewuste selectie.
6. **Scenes, live control & Flow Intelligence** — sectieherkenning, harmonische voorstellen en AI-ondersteunde overgangen.
7. **Logic-integratie & product-hardening** — export, herstel, performance, compatibiliteit en releasekwaliteit.

Elke fase heeft een eigen Markdown-specificatie. Start een volgende fase pas wanneer de acceptatiecriteria van de huidige fase aantoonbaar zijn gehaald.

## Technische uitgangspunten
- **C++ / JUCE:** audio-engine, audio/MIDI-I/O, DSP, mixer en aanvankelijk plug-in-hosting.
- **Swift:** macOS-integratie, app-shell en Apple-frameworks.
- **Rust:** optioneel voor analyse/intelligentie als benchmarks of isolatie aantoonbare meerwaarde geven.
- **Core ML:** lokale inferentie, buiten de realtime audio-thread.
- **Deterministische scheduler:** voert vooraf voorbereide acties uit op exacte muzikale grenzen.
- **Projectdata:** versieerbaar schema, expliciete migraties en herstelbare opslag.

## Niet-doelen voor de eerste versie
- Geen volledige vervanging van Logic Pro of Ableton Live.
- Geen cloud-AI of internetverbinding vereist voor de kern.
- Geen AI-beslissingen, locks, geheugenallocaties of bestandstoegang in de realtime audio-callback.
- Geen automatische destructieve wijziging van MIDI of audio.

Zie `00_GUARDRAILS.md` voor bindende ontwikkelregels.
