# Fase 4 — Plug-in hosting

## Doel
Instrumenten en effecten van derden gebruiken zonder dat Flow zijn eigen transport, projectmodel of mixer verliest.

## Functionaliteit
- AU-hosting als eerste macOS-doel.
- VST3-hosting pas na validatie van JUCE-ondersteuning, licentievoorwaarden en distributie-eisen.
- Plug-in scan, metadata, categorieën en favorieten.
- Instrumenten op MIDI-tracks en effecten op mixerkanalen.
- Plug-invensters openen/sluiten.
- Parameters en plug-instate opslaan/herstellen.
- Missing-plugin-melding en bypass-/herstelpad.

## Architectuur
- Plug-in host als afgebakende adapterlaag.
- Plug-instate opslaan als opaque state plus metadata.
- Valideer I/O-layouts en sample-rate/buffervereisten.
- Behandel plug-ins als onbetrouwbare externe code.
- Onderzoek crash-isolatie via afzonderlijk proces als technische spike; claim geen isolatie zolang die niet is geïmplementeerd.

## Acceptatiecriteria
- AU-scan en laden werkt op afgesproken macOS-versies.
- Instrument- en effect-routing is correct.
- Plug-inparameters en state herstellen na heropenen.
- Ontbrekende of falende plug-ins veroorzaken geen verlies van projectdata.
- Compatibiliteitsmatrix en beperkingen zijn gedocumenteerd.
- Langdurige sessie met meerdere plug-ins slaagt voor stresstests.

## Vooruitblik fase 5
Maak instrument- en audiobroninterfaces generiek genoeg om de eigen sampler als interne instrumentbron aan te sluiten.
