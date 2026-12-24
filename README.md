# FlowLive

[![CI](https://github.com/Software-voor-jou/flow-live/actions/workflows/ci.yml/badge.svg)](https://github.com/Software-voor-jou/flow-live/actions/workflows/ci.yml)

A standalone macOS music environment that follows the musician, instead of the other way round.

FlowLive listens to free MIDI playing and finds the tempo, bars, chords and structure in it, live and afterwards.

**Active phase: 2 – MIDI layers and quantisation**, starting with live following. Plan: [docs/phase-2-plan.md](docs/phase-2-plan.md).
Some points of phase 1 are still open: [docs/phase-1-delivery.md](docs/phase-1-delivery.md).
Binding rules: [docs/blueprint/00_GUARDRAILS.md](docs/blueprint/00_GUARDRAILS.md).
The documents in `docs/` are in Dutch.

## Building on macOS

You need Xcode (or its command line tools), CMake 3.22 or newer and, the first time, an internet connection to fetch JUCE 9.0.7.

```bash
brew install cmake
scripts/build.sh
```

The script builds the app, runs the tests and opens the app. To work in Xcode, use `cmake -S . -B build-xcode -G Xcode`.

## Usage

1. Without a keyboard: open `examples/example.flow`, a simulated performance that speeds up and slows down.
2. With a keyboard: choose the MIDI input and press **Record** (or space). FlowLive waits for your first note; time starts there. You hear the instrument chosen under **Sound**.
3. While you play, the timeline fills with tempo, bars, chords and notes. On the left you see the current chord, the beat, the part and the bar within it. The view shows 16 bars and then scrolls; the zoom buttons show more or fewer.
   - **New part:** tap your pad, the **New part** button or return. The part starts at the next bar; if you are at most half a beat late, the bar that just began counts. With a new keyboard, FlowLive asks you once to choose a pad. An ordinary key works too, for example the lowest or highest. You can change it later with the button next to **Parts**.
4. After **Stop**, a more precise analysis finds the tempo curve, chords, key and phrases, each with a confidence percentage.
5. To correct the result:
   - drag beats in the ruler; right-click to add or remove a beat, or to make it the start of a bar;
   - use **½×** and **2×** if the tempo was read at double or half speed;
   - **Auto** analyses again, including older recordings with a newer version of FlowLive;
   - double-click a chord to rename it, drag its left edge to move it, right-click for more;
   - click a part to see its tempo, time signature and key; double-click to name it, drag its boundary to move it, right-click to split or merge.
6. **Export MIDI** creates a file with tempo, time signatures, markers and notes.

The interface is in English or Dutch. FlowLive follows the language of your Mac; the globe button at the bottom switches it.
Blue is a lower tempo, honey yellow a higher one. The bundle of lines widens where the analysis is less certain.

The **MIDI** button at the bottom shows every message from every connected device, with filters for device and type.

Keyboard shortcuts: space, return, P, L, ⌘N, ⌘O, ⌘S, ⌘E, ⌘Z, ⇧⌘Z. Zoom with ⌘ + scroll or by pinching.

## Loops and layers

1. Select a part and press the loop button or **L**. The part repeats in whole bars, with the breathing tempo you gave it.
2. Press **Record** or space and play over it. What you play is repeated from the next pass on, and you can go on adding for as many passes as you like; everything lands on the beat it was played on. Space again ends the layer, and the loop goes on.
3. On the left of the notes, every layer has mute (**M**), solo (**S**) and volume. Click the name of a layer to rename or remove it; undo brings it back.

The first layer sets the tempo; the others follow it. Your first take is never changed. The loop is as long as you played; right-click the part for another number of bars.
Every layer has an instrument of its own, so the same key in two layers does not cut the other off. At first that is a copy of layer 1. Click the name of a layer to choose another sound or to edit it. With the loop on, the button with **+** below the layers sets the sound of the next one, and the keyboard already sounds that way.
Up to eight layer instruments are loaded at a time; layers beyond that sound like layer 1. The volume of a layer changes how hard its notes are struck.

## Sound and click

- **Sound** (at the bottom): choose an Audio Unit instrument, the volumes, the output, the buffer size in samples and the sample rate. A smaller buffer responds faster; a larger one prevents crackles. **Edit sound** opens the Audio Unit's own window. If Pianoteq is installed, FlowLive picks it the first time.
- **Click** (at the bottom): a click at the detected tempo, higher on beat 1. Live, it starts as soon as the tempo is known.
- **P** or the play button: listen back to the recording with the click. Click in the tempo or notes lane to choose where to start.
- **Return** or the button left of loop: back to the beginning, or to the start of the loop. If it was playing, it goes on from there.
- If another app also listens to your keyboard, choose **No sound** under **Sound**; otherwise you hear everything twice.

## Layout

| Folder | Contents |
|---|---|
| `core/` | Domain, recording, analysis and MIDI export. No JUCE, no UI. |
| `storage/` | Reading and writing project files. |
| `app/` | JUCE app: MIDI input, sound, transport and timeline. |
| `assets/` | Logo, icons and the Dutch translation (`nl.txt`). |
| `tests/` | Unit, property, fuzz and stress tests. |
| `docs/` | Blueprint, architecture, project format and delivery notes, in Dutch. |

To test only the core, without JUCE: `cmake -S . -B build-core -DFLOW_BUILD_APP=OFF && cmake --build build-core && ctest --test-dir build-core`.
Add `-DFLOW_SANITIZE=ON` for sanitizers.

## License

Copyright © 2026 Software voor jou. FlowLive is licensed under the [GNU Affero General Public License v3.0](LICENSE).
JUCE is used under the same AGPLv3. The icons come from [Font Awesome Free](assets/icons/LICENSE.md) (CC BY 4.0).
