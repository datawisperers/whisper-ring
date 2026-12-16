#!/bin/sh
# Switch on TinyUSB's USB audio class in the Seeed nRF52 core (1.1.13), so the dongle can be a USB microphone.
# The core ships with audio off and its config isn't reachable from a sketch. Safe to run twice; keeps a backup.
#   sh usb_audio_patch.sh          apply
#   sh usb_audio_patch.sh undo     restore the original
set -e
D=$(arduino-cli config get directories.data 2>/dev/null || echo ~/Library/Arduino15)
F=$D/packages/Seeeduino/hardware/nrf52/1.1.13/libraries/Adafruit_TinyUSB_Arduino/src/arduino/ports/nrf/tusb_config_nrf.h
if [ "$1" = undo ]; then cp "$F.orig" "$F"; echo "restored"; exit 0; fi
grep -q "WHISPER_RING_AUDIO" "$F" && { echo "already patched"; exit 0; }
cp "$F" "$F.orig"
python3 - "$F" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
block = """
// WHISPER_RING_AUDIO: USB microphone (UAC2), 16 kHz mono 16-bit, for the Whisper Ring dongle (firmware/usb_audio_patch.sh)
#define CFG_TUD_AUDIO 1
#define CFG_TUD_AUDIO_FUNC_1_DESC_LEN TUD_AUDIO_MIC_ONE_CH_DESC_LEN
#define CFG_TUD_AUDIO_FUNC_1_N_AS_INT 1
#define CFG_TUD_AUDIO_FUNC_1_CTRL_BUF_SZ 64
#define CFG_TUD_AUDIO_ENABLE_EP_IN 1
#define CFG_TUD_AUDIO_FUNC_1_N_BYTES_PER_SAMPLE_TX 2
#define CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_TX 1
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX 34    // 16 samples a millisecond, plus one spare
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SW_BUF_SZ 272
"""
key = "#define CFG_TUD_VENDOR 1\n"
assert s.count(key) == 1
open(p, "w").write(s.replace(key, key + block))
PY
echo "patched $F"
