// ring_link.h - shared by ring_ble and dongle_ble (keep both copies identical).
// IMA ADPCM codec + BLE packet format.
#pragma once
#include <stdint.h>

// Custom 128-bit service and characteristic (Whisper Ring audio)
#define RING_SVC_UUID  "7a1e0001-5c2b-4f1a-9e3d-2b8f6c1a9e01"
#define RING_CHR_UUID  "7a1e0002-5c2b-4f1a-9e3d-2b8f6c1a9e01"

// One notification = one packet. First byte is the type.
//   'S' clip(u16)                                     clip started
//   'A' pred(i16) index(u8) pos(u32) nibbles...       audio: pos = sample offset in the clip
//                                                     of the first sample; 2 samples per byte,
//                                                     low nibble first; pred/index = decoder
//                                                     state before the first sample, so every
//                                                     packet decodes on its own (loss-tolerant)
//   'E' clip(u16) mic_drops(u32) link_drops(u32)      clip ended, ring-side drop counts (blocks)
//   'B' mv(u16) min_mv(u16) flags(u8) reset(u32) up_s(u32)   battery: mv now, min_mv lowest since the
//                                                     last 'B'; flags bit0 charging, bit1 USB power, bit2 button
//                                                     held; reset = RESETREAS at boot (0 = power-on/brownout);
//                                                     up_s = seconds since boot. Sent after connect, every 60 s,
//                                                     every 0.5 s while the button is held, and at clip end
// All little-endian.
#define PKT_AUDIO_HDR 8
#define PKT_MAX       244      // MTU 247 - 3

static inline void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
static inline void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static inline uint16_t get16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static inline uint32_t get32(const uint8_t *p) { return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// ---- IMA ADPCM (4 bits/sample, 4:1) ----
struct AdpcmState { int16_t pred; uint8_t index; };

static const int16_t ADPCM_STEP[89] = {
  7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
  50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
  337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
  2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
  15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t ADPCM_INDEX[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

// Decode one nibble, updating state; returns the sample. The encoder uses the same
// function to track the decoder exactly, so both sides stay bit-identical.
static inline int16_t adpcm_step(AdpcmState *s, uint8_t code) {
  int step = ADPCM_STEP[s->index];
  int diff = step >> 3;
  if (code & 4) diff += step;
  if (code & 2) diff += step >> 1;
  if (code & 1) diff += step >> 2;
  int p = s->pred + ((code & 8) ? -diff : diff);
  if (p > 32767) p = 32767; else if (p < -32768) p = -32768;
  s->pred = p;
  int i = s->index + ADPCM_INDEX[code];
  s->index = i < 0 ? 0 : (i > 88 ? 88 : i);
  return s->pred;
}

static inline uint8_t adpcm_code(const AdpcmState *s, int16_t x) {
  int step = ADPCM_STEP[s->index];
  int diff = x - s->pred;
  uint8_t code = 0;
  if (diff < 0) { code = 8; diff = -diff; }
  if (diff >= step) { code |= 4; diff -= step; }
  step >>= 1; if (diff >= step) { code |= 2; diff -= step; }
  step >>= 1; if (diff >= step) code |= 1;
  return code;
}

// n must be even; writes n/2 bytes
static inline void adpcm_encode(AdpcmState *s, const int16_t *in, uint8_t *out, int n) {
  for (int k = 0; k < n; k += 2) {
    uint8_t lo = adpcm_code(s, in[k]);     adpcm_step(s, lo);
    uint8_t hi = adpcm_code(s, in[k + 1]); adpcm_step(s, hi);
    out[k >> 1] = lo | (hi << 4);
  }
}

static inline void adpcm_decode(AdpcmState *s, const uint8_t *in, int16_t *out, int n) {
  for (int k = 0; k < n; k += 2) {
    out[k] = adpcm_step(s, in[k >> 1] & 15);
    out[k + 1] = adpcm_step(s, in[k >> 1] >> 4);
  }
}
