// Whisper Ring - BLE dongle (plug into the Mac or any PC)
// On USB it is three things at once (usb_dev.h): a microphone called "Whisper Ring", a keyboard that holds
// a key while the ring's button is held (Space by default, for Claude Code's /voice), and a serial port.
// The serial port takes text commands (settings panel: firmware/settings.html):
//   GET                          -> KEY <mod> <code> <mode> <lead_ms> <enter_ms>
//   SET <mod> <code> <mode> <lead_ms> [enter_ms]   saves to flash -> OK KEY ...  (enter_ms 0-5000:
//                                press Enter that long after the clip ends, 0 = off; left out = 0)
//   STREAM 1 / STREAM 0          turn the binary clip frames below on or off (mic_record.py sends STREAM 1)
//   (unasked) BAT <mv> <min_mv> <flags> <reset> <up_s> <age_s>   the ring's battery, from its 'B' packets
//                                (ring_link.h); also sent after GET. No 'W' in it, so mic_record skips it.
// Board: Seeed XIAO nRF52840 (plain, no Sense) (core "Seeed nRF52 Boards" 1.1.13)
// BLE central: scans for the ring's 128-bit service UUID, connects, subscribes, and
// reconnects after drops. Decodes the ring's IMA ADPCM and writes exactly the
// mic_test USB framing, so firmware/mic_record.py works unchanged on this port:
//   'W' 'S' 0 0                                  recording started
//   'W' 'R' <uint16 sample count, LE> <samples>  audio, always 256 samples (16 ms)
//   'W' 'E' 0 0                                  recording stopped
// Nothing else is printed on USB serial (unless DROP_TEXT is set below).
// Blue LED: on while connected. Red LED: 1 s flash after a clip that lost audio.

#include <Adafruit_TinyUSB.h>  // USB serial on this core; without it the link fails
#include <bluefruit.h>
#include "ring_link.h"
#include "usb_dev.h"

#define DROP_TEXT 0             // 1: print one text line of drop counts after each clip (no 'W' in it)
const int SAMPLES = 256;
const uint32_t MAX_GAP_FILL = 16000;  // lost audio up to 1 s is replaced by silence (keeps timing)
const uint32_t CLIP_TIMEOUT_MS = 1000; // no packets this long inside a clip: close it ourselves

BLEClientService ringSvc(RING_SVC_UUID);
BLEClientCharacteristic ringChr(RING_CHR_UUID);

// ---- packet queue: BLE task -> loop ----
const int QSLOTS = 32;
struct Packet { uint16_t len; uint8_t data[PKT_MAX]; };
Packet q[QSLOTS];
volatile uint8_t qHead = 0, qTail = 0;
volatile uint32_t qDrops = 0;
volatile bool linkLost = false;

void onNotify(BLEClientCharacteristic *chr, uint8_t *data, uint16_t len) {
  (void)chr;
  uint8_t next = (qHead + 1) % QSLOTS;
  if (next == qTail || len == 0 || len > PKT_MAX) { qDrops++; return; }
  memcpy(q[qHead].data, data, len);
  q[qHead].len = len;
  __DMB();
  qHead = next;
}

void onConnect(uint16_t h) {
  if (!ringSvc.discover(h) || !ringChr.discover() || !ringChr.enableNotify()) {
    Bluefruit.disconnect(h);    // not our ring after all; scanning restarts
  }
}
void onDisconnect(uint16_t h, uint8_t reason) { (void)h; (void)reason; linkLost = true; }

void onScan(ble_gap_evt_adv_report_t *report) {
  if (!Bluefruit.Central.connect(report)) Bluefruit.Scanner.resume();
}

void setup() {
  // Charge pin P0.13: leave it floating (input), as the core does. The dongle has no battery, but never drive
  // it HIGH on a board that does: that stops the charger (see ring_ble.ino).
  pinMode(PIN_CHARGING_CURRENT, INPUT);
  digitalWrite(LED_GREEN, HIGH); pinMode(LED_GREEN, OUTPUT);  // LEDs are active low
  digitalWrite(LED_RED, HIGH);   pinMode(LED_RED, OUTPUT);
  digitalWrite(LED_BLUE, HIGH);  pinMode(LED_BLUE, OUTPUT);
  bool usbOk = usbBegin();       // mic and keyboard, before anything else
  loadSettings();
  Serial.begin(115200);
  if (!usbOk) { for (int i = 0; i < 30; i++) { digitalWrite(LED_RED, !digitalRead(LED_RED)); delay(100); } }

  Bluefruit.autoConnLed(false);
  Bluefruit.configCentralBandwidth(BANDWIDTH_MAX);   // MTU 247, long connection events
  if (!Bluefruit.begin(0, 1)) { while (1) { digitalWrite(LED_RED, !digitalRead(LED_RED)); delay(100); } }
  Bluefruit.setName("WhisperDongle");
  Bluefruit.Central.setConnInterval(6, 12);          // 7.5-15 ms
  Bluefruit.Central.setConnectCallback(onConnect);
  Bluefruit.Central.setDisconnectCallback(onDisconnect);

  ringSvc.begin();
  ringChr.setNotifyCallback(onNotify, false);        // runs in the BLE task; only copies into q
  ringChr.begin();

  Bluefruit.Scanner.setRxCallback(onScan);
  Bluefruit.Scanner.restartOnDisconnect(true);
  Bluefruit.Scanner.setInterval(160, 80);            // 100 ms interval, 50 ms window
  Bluefruit.Scanner.filterUuid(ringSvc.uuid);
  Bluefruit.Scanner.useActiveScan(false);
  Bluefruit.Scanner.start(0);
}

// ---- USB output in mic_test framing ----
int16_t frame[SAMPLES];
int frameN = 0;
bool inClip = false;
uint32_t expected = 0, lastPktMs = 0, gapSamples = 0, clipQDrops0 = 0, redUntil = 0;
uint32_t ringMicDrops = 0, ringLinkDrops = 0;

bool streamOn = false;          // binary frames only when asked for (STREAM 1), so text commands stay readable

void marker(char kind) {
  if (Serial && streamOn) { uint8_t m[4] = {'W', (uint8_t)kind, 0, 0}; Serial.write(m, 4); }
}

void flushFrame() {
  if (Serial && streamOn) {
    uint8_t hdr[4] = {'W', 'R', SAMPLES & 0xFF, SAMPLES >> 8};
    Serial.write(hdr, 4);
    Serial.write((uint8_t *)frame, SAMPLES * 2);
  }
  frameN = 0;
}

void emit(const int16_t *s, int n) {
  while (n > 0) {
    int k = SAMPLES - frameN < n ? SAMPLES - frameN : n;
    if (s) memcpy(frame + frameN, s, k * 2); else memset(frame + frameN, 0, k * 2);
    usbPush(s, k);
    frameN += k; n -= k; if (s) s += k;
    if (frameN == SAMPLES) flushFrame();
  }
}

void beginClip(uint32_t startPos) {
  if (inClip) endClip();
  if (!micOpen) { rbR = rbW; primed = false; }   // nobody listening: drop the last clip's leftovers
  keyDown();
  inClip = true; expected = startPos; frameN = 0; gapSamples = 0;
  ringMicDrops = ringLinkDrops = 0; clipQDrops0 = qDrops;
  marker('S');
}

void endClip() {
  if (!inClip) return;
  if (frameN) emit(NULL, SAMPLES - frameN);   // pad the last partial frame with silence
  marker('E');
  inClip = false;
  uint32_t qd = qDrops - clipQDrops0;
  if (ringMicDrops || ringLinkDrops || gapSamples || qd) redUntil = millis() + 1000;
#if DROP_TEXT
  if (Serial) Serial.printf("drops mic=%lu link=%lu gap_samples=%lu rx_queue=%lu\n",
                            (unsigned long)ringMicDrops, (unsigned long)ringLinkDrops,
                            (unsigned long)gapSamples, (unsigned long)qd);
#endif
}

// ---- ring battery, from 'B' packets ----
uint16_t batMv = 0, batMinMv = 0; uint8_t batFlags = 0; uint32_t batReset = 0, batUp = 0, batAtMs = 0;

void printBattery() {
  if (!Serial || !batAtMs) return;
  Serial.printf("BAT %u %u %u %lu %lu %lu\n", batMv, batMinMv, batFlags, (unsigned long)batReset,
                (unsigned long)batUp, (unsigned long)((millis() - batAtMs) / 1000));
}

void handle(const uint8_t *p, uint16_t len) {
  if (p[0] == 'B' && len >= 14) {          // not audio: doesn't keep a clip alive
    batMv = get16(p + 1); batMinMv = get16(p + 3); batFlags = p[5];
    batReset = get32(p + 6); batUp = get32(p + 10); batAtMs = millis();
    printBattery();
    return;
  }
  lastPktMs = millis();
  if (p[0] == 'S' && len >= 3) beginClip(0);
  else if (p[0] == 'E' && len >= 11) {
    ringMicDrops = get32(p + 3); ringLinkDrops = get32(p + 7);
    endClip();
  } else if (p[0] == 'A' && len > PKT_AUDIO_HDR) {
    AdpcmState st; st.pred = (int16_t)get16(p + 1); st.index = p[3] > 88 ? 88 : p[3];
    uint32_t pos = get32(p + 4);
    int n = (len - PKT_AUDIO_HDR) * 2;
    if (!inClip) beginClip(pos);             // missed the start packet
    if (pos < expected) return;              // duplicate or stale
    if (pos > expected) {                    // packets lost on the way
      uint32_t gap = pos - expected;
      gapSamples += gap;
      if (gap <= MAX_GAP_FILL) emit(NULL, gap);
    }
    static int16_t pcm[2 * PKT_MAX];
    adpcm_decode(&st, p + PKT_AUDIO_HDR, pcm, n);
    emit(pcm, n);
    expected = pos + n;
  }
}

void loop() {
  uint32_t now = millis();
  digitalWrite(LED_BLUE, Bluefruit.Central.connected() ? LOW : HIGH);
  digitalWrite(LED_RED, (int32_t)(redUntil - now) > 0 ? LOW : HIGH);

  bool lost = linkLost;           // read first: packets queued before a drop belong to the old clip
  bool any = false;
  while (qTail != qHead) {
    __DMB();
    handle(q[qTail].data, q[qTail].len);
    qTail = (qTail + 1) % QSLOTS;
    any = true;
  }
  if (lost) { linkLost = false; endClip(); }
  // Fresh clock, signed: `now` was read before the queue was handled, so a packet handled since makes
  // now - lastPktMs wrap to a huge number and closed the clip every few frames (2 Dec: one hold, many clips)
  if (inClip && (int32_t)(millis() - lastPktMs) > (int32_t)CLIP_TIMEOUT_MS) endClip();
  if (keyHeld && !inClip && (audioDrained() || !micOpen)) { keyUp(); if (!micOpen) { rbR = rbW; primed = false; } }
  serialCommands();
  enterTick();
  if (!any) delay(1);
}

void serialCommands() {
  static char line[48]; static uint8_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') { if (n < sizeof line - 1) line[n++] = c; continue; }
    line[n] = 0; n = 0;
    int a, b, m, l, e = 0, got;
    if (!strcmp(line, "GET")) { Serial.printf("KEY %u %u %u %u %u\n", keyset.mod, keyset.code, keyset.mode, keyset.lead_ms, keyset.enter_ms); printBattery(); }
    else if (((got = sscanf(line, "SET %d %d %d %d %d", &a, &b, &m, &l, &e)) == 4 || got == 5) && e >= 0 && e <= 5000 && a >= 0 && a < 256 && b >= 0 && b < 256 && (m == 0 || m == 1) && l >= 0 && l <= 2000) {
      keyset.mod = a; keyset.code = b; keyset.mode = m; keyset.lead_ms = l; keyset.enter_ms = e; saveSettings();
      Serial.printf("OK KEY %u %u %u %u %u\n", keyset.mod, keyset.code, keyset.mode, keyset.lead_ms, keyset.enter_ms);
    }
    else if (!strcmp(line, "STREAM 1")) streamOn = true;
    else if (!strcmp(line, "STREAM 0")) streamOn = false;
    else if (line[0]) Serial.println("ERR");
  }
}
