# Firmware

| Folder | Board | What it does |
|---|---|---|
| `ring_ble/` | XIAO nRF52840 **Sense** | Reads the PDM mic while you talk, compresses it, and streams it over BLE |
| `dongle_ble/` | XIAO nRF52840 | Receives the stream and acts as a USB microphone, keyboard and serial port |
| `settings.html` | Chrome or Edge | Sets the dongle's hotkey and shows the ring's battery, over Web Serial |

Prebuilt `ring.uf2` and `dongle.uf2` are in this folder. To flash one, double-tap the board's reset button and copy the file onto the drive that appears.

## Build from source

You need [arduino-cli](https://arduino.github.io/arduino-cli/) and python3. Then run:

```sh
./build.sh
```

It installs Seeed's nRF52 core (1.1.13) if it's missing, switches on USB audio in that core with `usb_audio_patch.sh` (undo it with `sh usb_audio_patch.sh undo`), and writes `ring.uf2` and `dongle.uf2`.

## How the link works

- **Audio:** 16 kHz mono from the PDM mic, IMA ADPCM at 4:1. Each 16 ms block becomes one BLE notification, about 68 kbit/s in all. Every packet carries its own decoder state, so a lost packet costs only its own 16 ms.
- **Radio:** a custom 128-bit GATT service with one notify characteristic (`ring_link.h`; keep both copies identical). The dongle is the central: it scans for the service UUID, connects and subscribes. The ring asks for 2M PHY, MTU 247, and a 15 ms interval with slave latency, so it can sleep between packets.
- **Power:** the mic runs only while you're talking. With no dongle around, the ring stops advertising after 60 s until the next press.
- **Button:** a hold records while held; a quick tap (under 0.4 s) keeps recording until the next press, up to 5 minutes.
- **Dongle:** it turns clips back into 16 kHz PCM for USB audio (UAC2), and presses your hotkey when a clip starts and ends. The audio is held back by the lead-in so your app is listening before your first word.
- **Battery:** the ring sends its voltage, the lowest voltage under load and its charge state to the dongle once a minute. `settings.html` shows them.

## Serial commands (dongle, 115200 baud)

| Command | Reply |
|---|---|
| `GET` | `KEY <mod> <code> <mode> <lead_ms> <enter_ms>` and the last battery report |
| `SET <mod> <code> <mode> <lead_ms> [enter_ms]` | Saves to flash and replies `OK KEY ...`. Mode 0 = hold, 1 = tap; `enter_ms` 0 = off |
| `STREAM 1` | Also sends the raw clips over serial, for `mic_record.py`, which saves each clip as a WAV file |

## One rule if you change the ring code

Never drive pin **P0.13** HIGH. It sets the charger's current; HIGH stops the battery charging even though the charge light is on. Leave it as an input (50 mA charge, right for the 50 mAh cell).
