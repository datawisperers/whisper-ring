<p align="center">
  <img alt="Whisper AI Ring: a white 3D-printed AI ring with a mic grille and a dark push-to-talk key" src="docs/images/hero-light.jpg" width="800">
</p>

<h1 align="center">Whisper AI Ring</h1>

<p align="center"><b>A 3D-printed AI ring you whisper to.</b><br>
Tap it, whisper, and your words land in Claude Code, Codex or any app.<br>
Open source · about $35 in parts · print it tonight.</p>

https://github.com/user-attachments/assets/168d2569-b373-4abd-af30-2472d14c72b6

<p align="center"><sub>32-second demo, sound on · voice by <a href="https://github.com/naklecha/caramel-2">Caramel-2</a></sub></p>

## Why

Talking to an AI is faster than typing, but nobody wants to dictate out loud in an open office. The ring puts the mic right at your mouth: you whisper, it hears you, and the people next to you don't.

It needs no app. A small USB dongle shows up on your computer as an ordinary **microphone and keyboard**, so it works with anything that already takes voice: Claude Code's `/voice`, Windows dictation (Win+H), Codex, Wispr Flow, and so on.

## How it works

```mermaid
flowchart LR
  A["Ring<br>mic + button"] -- "Bluetooth LE<br>compressed audio" --> B["USB dongle"]
  B -- "USB microphone" --> C["Your computer"]
  B -- "USB keyboard<br>(your hotkey)" --> C
```

- **Hold** the button to talk, or **tap** once to start and tap again to stop. The green light shows when it's listening.
- On each press the dongle sends a hotkey of your choice (Space, Win+H, F13, anything) to start your app's dictation, and the audio follows as a USB mic.
- Optional: press **Enter** after you stop, so the text is sent straight away.

## Inside

<p align="center">
  <img alt="The ring coming apart: two printed halves, the XIAO board, the battery, the switch and the key" src="docs/images/explode-light.gif" width="720">
</p>

Two printed halves, a Seeed XIAO nRF52840 Sense, a 50 mAh LiPo, a tact switch and a printed key. No glue is needed until you're happy with it.

<p align="center">
  <img alt="The printed ring" src="docs/images/ring-photo.jpg" width="260">
  <img alt="The ring, worn" src="docs/images/worn.jpg" width="260">
  <img alt="The USB dongle, plugged in" src="docs/images/dongle.jpg" width="260">
</p>

<p align="center">
  <img alt="The bare electronics: XIAO nRF52840 Sense, 50 mAh LiPo and the push-to-talk switch, wired and taped into one block" src="docs/images/electronics.jpg" width="300">
  <img alt="Wiring diagram: battery to BAT+ and BAT-, switch to D6 and GND" src="docs/images/wiring.png" width="480">
</p>

<details>
<summary><b>How it got here</b>: prototypes from the lab</summary>
<p align="center"><img alt="Prototypes from November to December 2026: first print, battery and board fit, raised key, shell variations, clip test, rough shell, key click test, split housing, on the finger, assembled ring" src="docs/images/prototypes.jpg" width="760"></p>
</details>

## What you need

| Part | Qty | Price | Where |
|---|---|---|---|
| Seeed XIAO nRF52840 **Sense** (the ring; has the mic) | 1 | $15.90 | [Seeed](https://www.seeedstudio.com/Seeed-XIAO-BLE-Sense-nRF52840-p-5253.html) · [DigiKey](https://www.digikey.com/en/products/detail/seeed-technology-co-ltd/102010469/16652896) |
| Seeed XIAO nRF52840, plain (the dongle) | 1 | $9.90 | [Seeed](https://www.seeedstudio.com/Seeed-XIAO-BLE-nRF52840-p-5201.html) · [DigiKey](https://www.digikey.com/en/products/detail/seeed-technology-co-ltd/102010448/16652893) |
| LiPo 301220, 3.7 V 50 mAh, with protection board (about 20 × 12 × 3 mm) | 1 | ~$8 | Amazon or AliExpress: search "301220 50mAh" |
| Tact switch 3 × 4 × 2 mm, SMD, 2-pin (XUNPU TS-1088) | 1 | <$1 | [LCSC C720477](https://www.lcsc.com/product-detail/C720477.html) or any "3x4x2 tact switch" pack |
| 30 AWG silicone wire, Kapton tape, PLA, superglue | | | [wire](https://www.adafruit.com/product/3164) |
| **Total** | | **~$35** | |

Tools: a 3D printer (tuned on a Bambu P1S), a fine-tip soldering iron, and a USB-C cable.

## Build it

1. **Print** the five parts in [`hardware/stl`](hardware/stl): two ring halves, the key, and the dongle's sleeve and tray. That's about 90 minutes in PLA. Settings are in the [build guide](docs/BUILD.md#1-print).
2. **Solder** six wires: battery to the board, and the switch to D6 and GND. See the [wiring diagram](docs/images/wiring.png).
3. **Flash** both boards. No toolchain is needed: double-tap the board's reset button, and it shows up as a USB drive. Drag the file on:
   - the ring (Sense) gets [`firmware/ring.uf2`](firmware/ring.uf2)
   - the dongle gets [`firmware/dongle.uf2`](firmware/dongle.uf2)
4. **Assemble:** lay the parts into one half, close the other over them, and pin the halves with filament. Full steps with photos are in the [build guide](docs/BUILD.md).
5. **Set your hotkey:** open [`firmware/settings.html`](firmware/settings.html) in Chrome or Edge, connect to the dongle, and pick your key. The setting is saved on the dongle, so it works on any computer.

## Use it

| App | Dongle setting | On the computer |
|---|---|---|
| Claude Code | Space, Hold | Choose **Whisper Ring** as the mic, then run `/voice hold` |
| Windows dictation (Codex, any app) | H + Win, Tap, Enter after 1000 ms | Choose **Whisper Ring** as the default mic |
| Anything else | Any key or combo | Bind that key to your dictation tool |

## Status

This is a working prototype (v0.37), not a product. It has been printed, assembled and used for dictation on macOS and Windows. Not measured yet: battery life per charge and range. The mic is off between presses, and the ring charges over its USB-C port.

Firmware: Arduino sketches on Seeed's nRF52 core. Audio is 16 kHz, sent as IMA ADPCM over BLE at about 68 kbit/s. Details are in [`firmware/README.md`](firmware/README.md).

## Contributing

Issues and pull requests are welcome, especially new ring shapes, a sizing guide, and battery-life numbers. If you build one, open an issue with a photo.

## License

[MIT](LICENSE): firmware, print files and docs.
