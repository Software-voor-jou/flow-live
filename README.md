# FlowLive

Zelfstandige macOS-muziekomgeving die de muzikant volgt in plaats van andersom.

**Actieve fase: 2 – MIDI-layers en quantisering**, te beginnen met live volgen. Plan: [docs/phase-2-plan.md](docs/phase-2-plan.md).
Van fase 1 staan nog punten open: [docs/phase-1-delivery.md](docs/phase-1-delivery.md).
Bindende regels: [docs/blueprint/00_GUARDRAILS.md](docs/blueprint/00_GUARDRAILS.md).

## Bouwen op macOS

Nodig: Xcode (of de command line tools), CMake 3.22 of nieuwer en de eerste keer internet, omdat JUCE 9.0.7 wordt opgehaald.

```bash
brew install cmake
scripts/build.sh
```

Het script bouwt, draait de tests en opent de app. Werken in Xcode kan met `cmake -S . -B build-xcode -G Xcode`.

## Gebruik

1. Zonder keyboard: open `examples/example.flow`, een gesimuleerde uitvoering met versnelling en vertraging.
2. Met keyboard: kies de MIDI-ingang en druk op **Record** (of spatie). FlowLive wacht op je eerste noot; daar begint de tijd. FlowLive maakt zelf nog geen geluid; laat een andere app, zoals Logic of MainStage, meeluisteren.
3. Tijdens het spelen vult de tijdlijn zich: tempo, maten, akkoorden en noten, met links groot het huidige akkoord, de tel, de fase en de maat daarbinnen. Er zijn 16 maten in beeld; daarna scrolt het. Met de zoomknoppen toon je er meer of minder.
   - **Nieuwe fase:** tik op je pad, op de knop **Nieuwe fase** of op return. De fase begint op de volgende maat; ben je hooguit een halve tel te laat, dan telt de maat die net begon. Bij een nieuw keyboard vraagt FlowLive je één keer een pad te kiezen (een gewone toets mag ook, bijvoorbeeld de laagste of hoogste); later kan dat met de knop bij **Fasen**.
4. Na **Stop** volgt een nauwkeuriger analyse van tempocurve, akkoorden, toonsoort en frases, elk met een zekerheidspercentage.
5. Corrigeren:
   - tellen in de maatbalk verslepen; rechtsklik om een tel toe te voegen, te verwijderen of als maatbegin te kiezen;
   - **½×** en **2×** als het tempo dubbel of half is gelezen;
   - **Auto** analyseert opnieuw, ook een oudere opname met een nieuwere versie van FlowLive;
   - dubbelklik op een akkoord om de naam te wijzigen, sleep de linkerrand om het te verplaatsen, rechtsklik voor meer;
   - klik op een fase om haar tempo, maatsoort en toonsoort te zien; dubbelklik om haar een naam te geven, sleep de grens om haar te verschuiven, rechtsklik om te splitsen of samen te voegen.
6. **Export MIDI** maakt een bestand met tempo, maatsoort, markers en noten.

De interface is Nederlands of Engels. FlowLive volgt de taal van je Mac; met de wereldbolknop onderin wissel je.
Blauw is een lager tempo, honinggeel een hoger tempo. De lijnenbundel wordt breder waar de analyse minder zeker is.

Met de knop **MIDI** onderin zie je elk bericht van elk aangesloten apparaat, te filteren op apparaat en type.

Sneltoetsen: spatie, return, ⌘N, ⌘O, ⌘S, ⌘E, ⌘Z, ⇧⌘Z. Zoomen: ⌘ + scrollen of knijpen.

## Indeling

| Map | Inhoud |
|---|---|
| `core/` | Domein, opname, analyse en MIDI-export. Zonder JUCE of UI. |
| `storage/` | Projectbestanden lezen en schrijven. |
| `app/` | JUCE-app: MIDI-ingang, transport en tijdlijn. |
| `assets/` | Logo, iconen en de Nederlandse vertaling (`nl.txt`). |
| `tests/` | Unit-, property-, fuzz- en stresstests. |
| `docs/` | Blauwdruk, architectuur, projectformaat en oplevering. |

Alleen de kern testen, zonder JUCE: `cmake -S . -B build-core -DFLOW_BUILD_APP=OFF && cmake --build build-core && ctest --test-dir build-core`.
Met sanitizers: voeg `-DFLOW_SANITIZE=ON` toe.

## Licentie

Copyright © 2026 Software voor jou. FlowLive valt onder de [GNU Affero General Public License v3.0](LICENSE).
JUCE wordt gebruikt onder dezelfde AGPLv3. De iconen komen uit [Font Awesome Free](assets/icons/LICENSE.md) (CC BY 4.0).
