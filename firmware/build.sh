#!/bin/sh
# Build both firmwares from source into ring.uf2 and dongle.uf2 (next to this script).
# You only need this if you change the code: prebuilt .uf2 files are already here.
# Needs: arduino-cli (https://arduino.github.io/arduino-cli/) and python3.
set -e
cd "$(dirname "$0")"
URL=https://files.seeedstudio.com/arduino/package_seeeduino_boards_index.json
arduino-cli core list | grep -q "Seeeduino:nrf52" || {
  arduino-cli core update-index --additional-urls $URL
  arduino-cli core install Seeeduino:nrf52@1.1.13 --additional-urls $URL
}
sh usb_audio_patch.sh                       # the dongle is a USB microphone: switch on USB audio in the core
# Seeed's core calls bare `python`, and its tools want a UTF-8 locale
python -c "" 2>/dev/null || { mkdir -p .shim; printf '#!/bin/sh\nexec python3 "$@"\n' > .shim/python; chmod +x .shim/python; PATH="$PWD/.shim:$PATH"; }
export LC_ALL=en_US.UTF-8 LANG=en_US.UTF-8
D=$(arduino-cli config get directories.data)
# keep your home folder path out of the binaries (library asserts embed file names)
P="--build-property compiler.c.extra_flags=-fmacro-prefix-map=$HOME=~ --build-property compiler.cpp.extra_flags=-fmacro-prefix-map=$HOME=~"
arduino-cli compile --fqbn Seeeduino:nrf52:xiaonRF52840Sense $P --output-dir build/ring ring_ble
arduino-cli compile --fqbn Seeeduino:nrf52:xiaonRF52840 $P --output-dir build/dongle dongle_ble
U=$D/packages/Seeeduino/hardware/nrf52/1.1.13/tools/uf2conv/uf2conv.py
python3 "$U" -f 0xADA52840 -c -o ring.uf2 build/ring/ring_ble.ino.hex
python3 "$U" -f 0xADA52840 -c -o dongle.uf2 build/dongle/dongle_ble.ino.hex
echo "Done: ring.uf2 and dongle.uf2"
