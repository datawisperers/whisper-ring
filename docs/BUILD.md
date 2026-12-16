# Build guide

About an evening: 90 minutes of printing, 30 minutes of soldering, 15 minutes to assemble and flash.

<p align="center">
  <img alt="Exploded view: half A, the board, the battery, the switch, the key and half B" src="images/exploded-light.jpg#gh-light-mode-only" width="640">
  <img alt="Exploded view: half A, the board, the battery, the switch, the key and half B" src="images/exploded-dark.jpg#gh-dark-mode-only" width="640">
</p>

## 1. Print

PLA on a textured PEI plate. Tuned on a Bambu P1S; any well-calibrated printer should do.

| File | Qty | Orientation | Layer | Supports |
|---|---|---|---|---|
| `ring_half_a.stl`, `ring_half_b.stl` | 1 each | Flat on the seam face (the big flat side) | 0.12 mm | Tree, **from the build plate only**: they grow up inside the cavity and never touch the outside |
| `ring_key.stl` | 1 (print 3 spares) | Cap face down, stem up | 0.08 mm | None |
| `dongle_sleeve.stl` | 1 | Standing on its open end | 0.12 mm | None |
| `dongle_tray.stl` | 1 | Flat, with the cap standing up | 0.08 mm | None |

- **Walls:** 8 loops on the ring halves, so they print solid.
- **Removing supports:** pull the support out of each half's cavity with tweezers, then scrape any leftovers off the ceiling with a craft knife. The halves only close if the cavity is clean.
- **Pins:** the halves line up on three pins. Cut three 5 mm pieces of 1.75 mm filament. They need no printing.
- **Ring size:** the bore is 21.0 mm (EU 66 / US 12). The size isn't a setting yet; scale the halves in the slicer if you need another size, and expect the fit to change.

## 2. Wire

![Wiring diagram](images/wiring.png)

| # | From | To | Wire |
|---|---|---|---|
| 1, 2 | Battery red | **BAT+** pad, underside of the board | 30 AWG red |
| 3, 6 | Battery black | **BAT−** pad | 30 AWG black |
| 4 | Switch pin 1 | **D6** | 30 AWG, about 6 cm |
| 5 | Switch pin 2 | **GND** | 30 AWG, about 6 cm |

- Solder the switch first and test the button over USB before you connect the battery.
- Do the battery last. Cut its leads one at a time so they never touch, and check with a multimeter that red is + (3.7 to 4.2 V).
- Insulate both splices with heat shrink or Kapton.
- Then tape the board and battery face to face with Kapton into one flat block, and fold the wires flat along it.

<p align="center"><img alt="Board and battery taped into one block" src="images/electronics.jpg" width="360"></p>

## 3. Flash

1. Plug a board in by USB-C and **double-tap its reset button**. A drive called `XIAO-SENSE` appears.
2. Drag the right file onto the drive and wait about 2 seconds. The board restarts by itself.
   - Ring (XIAO nRF52840 **Sense**): `firmware/ring.uf2`
   - Dongle (plain XIAO nRF52840): `firmware/dongle.uf2`
3. Check: with the dongle plugged in, the ring's blue light blinks while it searches and stays on for 2 seconds when it connects.

To build from source instead, see [`firmware/README.md`](../firmware/README.md).

## 4. Assemble the ring

1. Lay **half B** (the one with the mic holes) on the table, seam face up.
2. Push a filament pin halfway into each of its three holes.
3. **Key:** lay it in its cradle at the thumb end, with the cap outside in the round recess and the flange inside behind the wall.
4. **Switch:** put it in the pocket right behind the key, with its plunger against the key's flange.
5. **Battery and board block:** stand the battery on its long edge against half B's far wall, leads toward the USB end, with the board above it, components toward the face and the USB-C socket in its slot.
6. **Wires:** tuck them into the space beside the battery. Nothing may lie across the seam face.
7. **Half A:** lower it straight down onto the pins and press the two halves together.
8. **Check:** press the key (it should click), plug in USB, and push a paper clip into the reset hole on the face.
9. **Close it for good:** a few small dots of superglue on the seam face, away from the key. For a trial fit, tape is enough.

## 5. Assemble the dongle

1. Put the board on the tray, components up, with the USB-C socket pointing away from the cap.
2. Slide the tray into the sleeve's open end, floor edges in the grooves, until the pawl clicks into its notch.
3. To open it: push the pawl finger toward the middle through the slot underneath, then pull the cap out.

## 6. Set it up

Open [`firmware/settings.html`](../firmware/settings.html) in Chrome or Edge (they have Web Serial), click **Connect to dongle**, and pick the port named **Whisper Ring**. Choose:

- **Key:** what the dongle presses, for example Space for Claude Code, or H with Win for Windows dictation.
- **How:** *Hold* keeps the key down while you talk; *Tap* taps it once at the start and once at the end.
- **Lead-in:** how long the audio is held back, so your app is already listening when your first word arrives. Space needs about 400 ms; a key combo can use 0 to 100.
- **Then press Enter:** the delay before the dongle presses Enter after you stop (0 = off).

Then pick **Whisper Ring** as your microphone, in System Settings → Sound on a Mac or Settings → Sound → Input on Windows.

The settings page also shows the ring's battery voltage.

## Lights

| Board | Light | Meaning |
|---|---|---|
| Ring | green | listening |
| Ring | blue, short blink every 2 s | searching for the dongle |
| Ring | blue, solid for 2 s | just connected |
| Ring | all off | idle, or asleep after a minute with no dongle (press to wake) |
| Ring | red, fast blink | the radio or mic failed to start |
| Dongle | blue | ring connected |
| Dongle | red, 1 s | the last clip lost some audio |

## Troubleshooting

- **The battery dies after a word or two:** it isn't charging. Leave the ring on USB for an hour; the settings page shows the voltage climbing toward 4.2 V. If you change the firmware, never drive pin P0.13 HIGH: that stops the charger.
- **Recording stops and starts during one press:** the key is rocking on the switch. Check that the switch sits square behind the key.
- **Nothing types, but the key works:** the computer is using another microphone. Pick Whisper Ring as the default input.
- **The board won't show up as a drive:** double-tap reset faster, about two taps within half a second.
