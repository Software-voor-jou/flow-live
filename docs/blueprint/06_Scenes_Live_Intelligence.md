# Fase 6 — Scenes, live control & Flow Intelligence

## Doel
Flow als live-instrument laten functioneren: de muzikant bedient lagen en scenes, terwijl Flow Intelligence muzikale overgangsmomenten en harmonisch passende materialen voorstelt.

## Functionaliteit
- Scenes met MIDI-clips, audiofragmenten en loops.
- Live bediening via MIDI-controller: pads, knoppen en mappings.
- Scene/layer launch op volgende beat, maat of frasegrens.
- Crossfade en gecontroleerde scene-overgangen.
- Intenties zoals `BUILD_UP`, `BREAKDOWN`, `DROP`, `CALM_DOWN`, `TRANSITION` en `NEXT_SCENE`.
- Analyse van tempo, frase, harmonie, dynamiek en accenten.
- Akkoordherkenning en schatting van actuele toonsoort, inclusief modulaties en onzekerheid.
- Sectieherkenning: intro, couplet, refrein, break, build-up en drop. Labels zijn hypotheses en handmatig aanpasbaar.
- Harmonisch passende loop-, akkoord- en samplevoorstellen op basis van akkoorden, toonsoort, register en gewenste energie.
- Build-up kan spanning opbouwen door harmonisch passend te blijven, naar een doelakkoord te bewegen of tijdelijk spanning te creëren.
- On-device modelinferentie via Core ML of gevalideerde lokale runtime.
- Handmatige override en uitschakelbare AI.

## Architectuur
- `FlowIntelligence` analyseert en produceert voorstellen; voert geen audio uit.
- De live muzikale context bouwt voort op het contract uit fase 2.
- Muzikale context is een expliciet contract: tempo/beat, akkoordhypothese, toonsoorthypothese, sectiehypothese, energie/dynamiek en confidence per onderdeel.
- Harmonische matching gebruikt akkoordtonen, schaal, spanning, register en muzikale functie; niet alleen toonsoort.
- Samplemetadata vermeldt herkomst en confidence.
- Voorstel bevat intentie, target, confidence, vroegste moment, uiterste moment en geldigheidsduur.
- Deterministische scheduler valideert en plant acties op muzikale grenzen.
- Analyse en inferentie draaien op aparte threads, nooit in realtime audio callback.
- Voorkeuren alleen expliciet en lokaal leren; reset en uitschakeling bieden.

## Acceptatiecriteria
- Controller-input is betrouwbaar en remappable.
- Scene launches gebeuren op gekozen muzikale grens, ook als het tempo live wordt gevolgd.
- AI kan worden uitgeschakeld zonder verlies van kernfunctionaliteit.
- Lage confidence leidt niet tot onverwachte actie.
- Akkoord-, toonsoort- en sectieherkenning zijn corrigeerbaar en uitschakelbaar.
- Harmonisch voorstel toont waarom materiaal passend wordt geacht en biedt alternatief bij twijfel.
- Build-up houdt rekening met huidige sectie en harmonische beweging; testset bevat eenvoudige en ambigue/modulerende voorbeelden.
- Scheduler blijft deterministisch en testbaar zonder model.
- Live stresstest toont geen audio drop-outs door analyse/inferentie.
- Automatische acties zijn zichtbaar en handmatig te overrulen.

## Vooruitblik fase 7
Stabiliseer projectuitwisseling, Logic-export, herstel, performance, documentatie en distributie. Geen nieuwe creatieve hoofdmodules zonder productbesluit.
