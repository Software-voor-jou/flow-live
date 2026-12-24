# Bindende AI-ontwikkelguardrails

Deze regels gelden voor iedere AI-agent, code-assistent en menselijke bijdrager.

## Scope en werkwijze
- Werk uitsluitend aan de actieve fase en expliciet goedgekeurde backlog.
- Implementeer geen latere-fasefunctionaliteit alvast, behalve kleine gedocumenteerde architectuurhaakjes.
- Voeg geen dependencies of frameworks toe zonder motivatie en expliciete goedkeuring.
- Maak vóór structurele wijzigingen een voorstel met probleem, opties, impact en testplan.
- Verander publieke API's, projectformaten of modulegrenzen niet stilzwijgend.

## Realtime audio
In de realtime audio-callback zijn verboden:
- heapallocaties/deallocaties;
- mutexen, blocking locks, waits of condition variables;
- bestand-, netwerk- of console-I/O;
- blokkerende logging;
- Core ML of andere modelinferentie;
- onbegrensde loops of dynamische container-groei.

Gebruik vooraf gealloceerde buffers en realtime-veilige communicatie. De scheduler bereidt acties voor; de audio-thread voert uitsluitend begrensde, realtime-veilige opdrachten uit.

## Muzikale juistheid en bronbehoud
- Bewaar originele MIDI-events en oorspronkelijke timing.
- Quantisering is niet-destructief.
- Tempo-, akkoord-, toonsoort- en sectieanalyse representeren onzekerheid; forceer geen schijnprecisie.
- Akkoord- en sectiedetecties zijn hypotheses. Gebruikerscorrecties gaan voor automatische detectie.
- Harmonische compatibiliteit kijkt waar passend naar akkoordtonen, schaal, spanning, register en muzikale functie, niet alleen naar globale toonsoort.
- Samplemetadata vermeldt herkomst en waar relevant confidence.
- Overschrijf of verwijder gebruikersdata nooit automatisch.
- Bied undo/redo voor destructieve of moeilijk omkeerbare edits.

## AI- en modelregels
- AI doet voorstellen of classificeert intenties; voert geen audio uit.
- Modeluitvoer bevat confidence, tijdvenster en geldigheidsduur.
- Een deterministische scheduler valideert en plant acties.
- Bij lage confidence: niets automatisch veranderen; vraag bevestiging of wacht.
- Transponeer nooit stilzwijgend samples/loops en wijzig geen akkoordprogressies.
- AI-functies zijn uitschakelbaar; handmatige bediening blijft beschikbaar.
- Kernfunctionaliteit werkt lokaal; netwerk is optioneel.

## Architectuur en codekwaliteit
- Scheid audio-engine, muzikale analyse, UI en opslag.
- Gebruik expliciete interfaces en datacontracten; vermijd circulaire afhankelijkheden.
- Gebruik C++ RAII en sanitizers.
- Rust is optioneel; FFI gebruikt eenvoudige, versieerbare C-ABI-datatypen.
- Geen `unsafe` Rust zonder lokale veiligheidsmotivering en tests.

## Test- en kwaliteitslat
- Unit tests voor algoritmen en datacontracten.
- Property-based tests voor tempo, timing en transformaties.
- Fuzz tests voor MIDI-, project- en plug-in-input waar relevant.
- Stress- en regressietests.
- Sanitizers en static analysis in CI.
- Performance meten op echte Apple Silicon-hardware.
- Beschrijf teststappen reproduceerbaar.

## Privacy en betrouwbaarheid
- Geen telemetrie of upload van gebruikersaudio zonder expliciete toestemming.
- Plug-ins zijn externe, mogelijk instabiele code; ontwerp waar haalbaar crash-isolatie.
- Corrupte projectbestanden mogen geen bestaande data overschrijven.
- Autosave en herstelgedrag moeten expliciet zijn.

## Verplichte oplevering per taak
Iedere AI-agent rapporteert:
1. samenvatting van de wijziging;
2. aangepaste bestanden/modules;
3. architectuurbeslissingen en aannames;
4. uitgevoerde tests en resultaten;
5. bekende beperkingen en risico's;
6. eventuele afwijkingen van deze guardrails.

Bij onduidelijkheid: stel één gerichte vraag of doe een expliciet voorstel. Verzin geen productbeslissingen.
