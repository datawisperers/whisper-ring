// Whisper Ring - push-to-talk over BLE (ring side)
// Board: Seeed XIAO nRF52840 Sense (core "Seeed nRF52 Boards" 1.1.13)
// Hold the button on D6 (or tap it once to latch, tap again to stop): green LED on, PDM mic (16 kHz mono 16-bit) is IMA-ADPCM
// encoded (4:1, 64 kbit/s) and notified to the dongle (dongle_ble), which turns it
// back into the same USB frames as mic_test, so mic_record.py works unchanged.
// Blue LED: short blink every 2 s while searching, solid for 2 s after the dongle connects.
// Power: the mic (PDM) only runs while the button is held; the idle connection uses slave
// latency, so the radio wakes about twice a second. With no dongle around, the ring only
// searches for SEARCH_S after boot, a disconnect or a button press, then goes quiet (radio
// and LEDs off) until the button is pressed again.
// Battery: 'B' packets (ring_link.h) carry the battery voltage, the lowest voltage under load, charge state
// and the reset reason, so the dongle can show whether the battery sags or the ring restarts mid-word.
// Packet format and codec: ring_link.h. Notes: ../BLE_README.md.

#include <Adafruit_TinyUSB.h>  // USB serial on this core; without it the link fails
#include <bluefruit.h>
#include <PDM.h>
#include "ring_link.h"

#if !defined(ARDUINO_Seeed_XIAO_nRF52840_Sense) && !defined(ARDUINO_Seeed_XIAO_nRF52840_Sense_Plus)
#error "Select Seeed XIAO nRF52840 Sense"
#endif

const uint32_t DEBOUNCE_MS = 20;    // press: start after 20 ms closed
const uint32_t RELEASE_MS = 250;    // release: stop only after 250 ms open. In the closed ring (2 Dec) the contact
                                    // flickered open mid-hold and one hold became several short clips
const uint32_t TAP_MS = 400;       // press shorter than this = tap: latch recording on until the next press
const uint32_t LATCH_MAX_MS = 300000;  // a latched clip stops by itself after 5 min
const uint16_t SEARCH_S = 60;    // how long to look for the dongle before going quiet
const int MIC_GAIN = 40;        // PDM gain register: 40 = 0 dB, 0.5 dB per step. Set AFTER PDM.begin,
                                // which resets it to 20 (-10 dB): mic_test's setGain(30) never took effect
const int SETTLE_BLOCKS = 3;    // drop the first 48 ms after the mic powers up
const int SAMPLES = 256;        // per PDM callback, 16 ms at 16 kHz
const int SLOTS = 16;           // 256 ms of PCM between the mic interrupt and the BLE sender
int16_t ring[SLOTS][SAMPLES];
uint32_t slotBlock[SLOTS];
uint32_t clipStartBlock = 0;    // first block that belongs to the clip      // running block number of each slot (gives the sample position)
volatile uint8_t head = 0, tail = 0;   // ISR owns head, loop owns tail
volatile uint32_t blockCount = 0;   // blocks the mic has produced, including dropped ones
volatile uint32_t micDrops = 0;     // blocks lost because the sender fell behind

BLEService audioSvc(RING_SVC_UUID);
BLECharacteristic audioChr(RING_CHR_UUID);

void onPDMdata() {               // interrupt: never waits for BLE, drops instead
  int bytes = PDM.available();
  uint32_t n = blockCount++;
  uint8_t next = (head + 1) % SLOTS;
  if (next == tail) {
    static int16_t junk[SAMPLES];
    PDM.read(junk, bytes);
    micDrops++;
    return;
  }
  PDM.read(ring[head], bytes);
  slotBlock[head] = n;
  head = next;
}

// ---- connection state (callbacks run in the BLE task) ----
volatile uint16_t connHdl = BLE_CONN_HANDLE_INVALID;
volatile uint32_t connMs = 0;
uint8_t linkStep = 0;           // staggered PHY / data length / MTU requests after connect

extern volatile bool batDue;
void onConnect(uint16_t h) { connHdl = h; connMs = millis(); linkStep = 0; batDue = true; }
void onDisconnect(uint16_t h, uint8_t reason) { (void)h; (void)reason; connHdl = BLE_CONN_HANDLE_INVALID; }

bool linkReady() {
  uint16_t h = connHdl;
  return h != BLE_CONN_HANDLE_INVALID && audioChr.notifyEnabled(h);
}

void linkTune() {               // ask for 2M PHY, long LL packets, big MTU; each may be refused
  uint16_t h = connHdl;
  if (h == BLE_CONN_HANDLE_INVALID || linkStep >= 4) return;
  uint32_t t = millis() - connMs;
  BLEConnection *c = Bluefruit.Connection(h);
  if (!c) return;
  if (linkStep == 0 && t > 100) { c->requestPHY(BLE_GAP_PHY_2MBPS); linkStep = 1; }
  else if (linkStep == 1 && t > 400) { c->requestDataLengthUpdate(); linkStep = 2; }
  else if (linkStep == 2 && t > 700) { c->requestMtuExchange(247); linkStep = 3; }
  // 15 ms interval for streaming, but slave latency 30 lets the ring sleep through up to
  // 30 events (~0.5 s) while it has nothing to send; it wakes at once when audio is queued.
  else if (linkStep == 3 && t > 1000) { c->requestConnectionParameter(12, 30, 400); linkStep = 4; }
}

// ---- battery: XIAO divider 1M / 510k on P0.31, enabled by P0.14 LOW (keep it LOW: HIGH puts the full
// battery voltage on P0.31). ~CHG on P0.17 is LOW while charging. ----
const uint32_t BAT_IDLE_MS = 60000, BAT_HELD_MS = 500;
uint16_t batMin = 0xFFFF;
uint32_t batSentMs = 0;
volatile bool batDue = false;          // send one soon (after connect, at clip end)

uint16_t readBatMv() {
  uint32_t sum = 0;
  for (int i = 0; i < 4; i++) sum += analogRead(PIN_VBAT);
  uint16_t mv = (uint16_t)(sum / 4 * 2400UL / 4095 * 1510 / 510);   // 2.4 V full scale, divider x2.96
  if (mv < batMin) batMin = mv;
  return mv;
}

void setup() {
  // Charge current 50 mA: P0.13 must FLOAT (input), as the core's initVariant leaves it. Output LOW would be
  // 100 mA. Never drive it HIGH: until 6 Dec this sketch did, and the battery lost charge on USB with the
  // charge light on (HIGH feeds current into the charger's current-set pin).
  pinMode(PIN_CHARGING_CURRENT, INPUT);
  pinMode(D6, INPUT_PULLUP);
  pinMode(VBAT_ENABLE, OUTPUT); digitalWrite(VBAT_ENABLE, LOW);   // battery divider on (about 3 uA)
  pinMode(23, INPUT_PULLUP);                                      // D23 = P0.17, ~CHG
  analogReference(AR_INTERNAL_2_4);
  analogReadResolution(12);
  digitalWrite(LED_GREEN, HIGH); pinMode(LED_GREEN, OUTPUT);  // LEDs are active low
  digitalWrite(LED_RED, HIGH);   pinMode(LED_RED, OUTPUT);
  digitalWrite(LED_BLUE, HIGH);  pinMode(LED_BLUE, OUTPUT);
  Serial.begin(115200);          // optional: clip stats as text when plugged into USB

  Bluefruit.autoConnLed(false);                   // we drive the blue LED ourselves
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);   // MTU 247, long connection events
  if (!Bluefruit.begin(1, 0)) fail();
  Bluefruit.setName("WhisperRing");
  Bluefruit.setTxPower(0);
  Bluefruit.Periph.setConnInterval(6, 12);        // 7.5-15 ms
  Bluefruit.Periph.setConnectCallback(onConnect);
  Bluefruit.Periph.setDisconnectCallback(onDisconnect);

  audioSvc.begin();
  audioChr.setProperties(CHR_PROPS_NOTIFY);
  audioChr.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  audioChr.setMaxLen(PKT_MAX);
  audioChr.begin();

  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addService(audioSvc);     // 128-bit UUID in the advert: the dongle filters on it
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 668);     // 20 ms for the first 10 s (quick reconnect), then 417.5 ms
  Bluefruit.Advertising.setFastTimeout(10);
  Bluefruit.Advertising.start(SEARCH_S);          // stops by itself; a disconnect restarts it with the same timeout

  PDM.onReceive(onPDMdata);
  PDM.setBufferSize(SAMPLES * 2);  // mic stays off until the button is pressed
}

void micOn() {
  noInterrupts(); tail = head; clipStartBlock = blockCount + SETTLE_BLOCKS; micDrops = 0; interrupts();
  if (!PDM.begin(1, 16000)) fail();
  PDM.setGain(MIC_GAIN);
}

void micOff() {
  PDM.end();                     // also powers the mic down (PIN_PDM_PWR)
  sd_clock_hfclk_release();      // PDM.begin requested the 64 MHz crystal and PDM.end leaves it on;
                                 // the SoftDevice still starts it itself for radio events
}

void fail() { while (1) { digitalWrite(LED_RED, !digitalRead(LED_RED)); delay(100); } }  // fast red blink

// ---- clip state ----
bool recording = false, lastRaw = false, streaming = false, held = false, latched = false;
uint32_t pressMs = 0;
uint32_t lastChangeMs = 0, linkDrops = 0, clipBlocks = 0;
uint16_t clipNo = 0;
AdpcmState enc;
uint8_t pkt[PKT_MAX];

bool sendPkt(const uint8_t *p, uint16_t len) {   // waits at most ~100 ms per try (library limit)
  uint16_t h = connHdl;
  return h != BLE_CONN_HANDLE_INVALID && audioChr.notify(h, p, len);
}

void sendBattery() {
  uint16_t mv = readBatMv();
  uint32_t usb = 0; sd_power_usbregstatus_get(&usb);
  uint8_t flags = (digitalRead(23) == LOW ? 1 : 0) | ((usb & 1) ? 2 : 0) | (recording ? 4 : 0);
  uint8_t b[14];
  b[0] = 'B'; put16(b + 1, mv); put16(b + 3, batMin); b[5] = flags;
  put32(b + 6, readResetReason()); put32(b + 10, millis() / 1000);
  if (sendPkt(b, sizeof b)) { batMin = 0xFFFF; batSentMs = millis(); batDue = false; }
  if (Serial) Serial.printf("battery %u mV (lowest %u), charging %u, usb %u, held %u\n", mv, b[3] | (b[4] << 8), flags & 1, (flags >> 1) & 1, (flags >> 2) & 1);
}

void startClip() {
  noInterrupts();                // link may come up mid-hold: start the clip from now
  tail = head;
  if (blockCount > clipStartBlock) clipStartBlock = blockCount;
  micDrops = 0;
  interrupts();
  enc.pred = 0; enc.index = 0;
  linkDrops = 0; clipBlocks = 0; clipNo++;
  pkt[0] = 'S'; put16(pkt + 1, clipNo);
  streaming = sendPkt(pkt, 3) || sendPkt(pkt, 3);
}

void sendBlock(const int16_t *pcm, uint32_t block) {
  uint16_t h = connHdl;
  BLEConnection *c = h != BLE_CONN_HANDLE_INVALID ? Bluefruit.Connection(h) : NULL;
  int room = (c ? c->getMtu() : 23) - 3;
  if (room > PKT_MAX) room = PKT_MAX;
  int chunk = ((room - PKT_AUDIO_HDR) * 2) & ~1;  // samples per packet
  if (chunk > SAMPLES) chunk = SAMPLES;
  uint32_t pos = (block - clipStartBlock) * SAMPLES;
  clipBlocks++;
  for (int off = 0; off < SAMPLES; off += chunk) {
    int n = SAMPLES - off < chunk ? SAMPLES - off : chunk;
    pkt[0] = 'A'; put16(pkt + 1, (uint16_t)enc.pred); pkt[3] = enc.index; put32(pkt + 4, pos + off);
    adpcm_encode(&enc, pcm + off, pkt + PKT_AUDIO_HDR, n);
    if (!sendPkt(pkt, PKT_AUDIO_HDR + n / 2)) { linkDrops++; return; }  // rest of this block is lost
  }
}

void endClip(uint32_t endBlock) {
  while (tail != head && slotBlock[tail] < endBlock) {   // flush what was captured before release
    if (linkReady() && slotBlock[tail] >= clipStartBlock) sendBlock(ring[tail], slotBlock[tail]);
    tail = (tail + 1) % SLOTS;
  }
  uint32_t md = micDrops;
  pkt[0] = 'E'; put16(pkt + 1, clipNo); put32(pkt + 3, md); put32(pkt + 7, linkDrops);
  if (linkReady() && !sendPkt(pkt, 11)) sendPkt(pkt, 11);
  streaming = false;
  batDue = true;
  if (Serial) {
    uint16_t h = connHdl;
    BLEConnection *c = h != BLE_CONN_HANDLE_INVALID ? Bluefruit.Connection(h) : NULL;
    Serial.printf("clip %u: %lu blocks sent, mic drops %lu, link drops %lu", clipNo,
                  (unsigned long)clipBlocks, (unsigned long)md, (unsigned long)linkDrops);
    if (c) Serial.printf(", mtu %u, phy %u, data len %u", c->getMtu(), c->getPHY(), c->getDataLength());
    Serial.println();
  }
}

void recStart() {
  recording = true;
  // A press with no link wakes the search again (fast advertising, so the dongle finds it in about a second)
  if (connHdl == BLE_CONN_HANDLE_INVALID && !Bluefruit.Advertising.isRunning()) Bluefruit.Advertising.start(SEARCH_S);
  readBatMv(); micOn();          // voltage just before the load
}

void recStop() {
  recording = false;
  uint32_t endBlock = blockCount;
  micOff();
  if (streaming) endClip(endBlock);
  tail = head;
}

void updateLeds() {
  uint32_t now = millis();
  bool blue;
  if (connHdl == BLE_CONN_HANDLE_INVALID) blue = Bluefruit.Advertising.isRunning() && (now % 2000) < 40;  // 40 ms blink every 2 s, only while searching
  else blue = now - connMs < 2000;                                   // solid 2 s after connect
  digitalWrite(LED_BLUE, blue ? LOW : HIGH);
  digitalWrite(LED_GREEN, recording ? LOW : HIGH);
}

void loop() {
  linkTune();
  updateLeds();

  // Debounced button. Hold = record while held. Quick tap (released within TAP_MS) = latch: keep
  // recording, green LED on, until the next press (or LATCH_MAX_MS). The dongle sees one clip either way.
  bool raw = digitalRead(D6) == LOW;
  uint32_t now = millis();
  if (raw != lastRaw) { lastRaw = raw; lastChangeMs = now; }
  if (raw != held && now - lastChangeMs >= (raw ? DEBOUNCE_MS : RELEASE_MS)) {
    held = raw;
    if (held) {
      if (recording) { latched = false; recStop(); }          // second press ends a latched clip
      else { recStart(); pressMs = now; }
    } else if (recording && !latched) {
      if (lastChangeMs - pressMs < TAP_MS) latched = true;     // quick tap: keep going
      else recStop();
    }
  }
  if (latched && now - pressMs > LATCH_MAX_MS) { latched = false; recStop(); }   // forgot to stop: save the battery
  if (recording && !streaming && linkReady()) startClip();   // also starts if the link comes up mid-hold
  if (streaming && !linkReady()) streaming = false;            // dropped: the dongle closes the clip

  // Battery: sample every 20 ms while held (catches the sag), send on schedule
  static uint32_t batSampleMs = 0;
  if (recording && now - batSampleMs >= 20) { batSampleMs = now; readBatMv(); }
  if (linkReady() && millis() - connMs > 1500 &&
      (batDue || millis() - batSentMs >= (recording ? BAT_HELD_MS : BAT_IDLE_MS))) sendBattery();
  // USB serial command "DFU": restart into the UF2 bootloader (flash without the reset double-tap)
  static char cmd[8]; static uint8_t cmdN = 0;
  while (Serial && Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { cmd[cmdN] = 0; cmdN = 0; if (!strcmp(cmd, "DFU")) { Serial.flush(); delay(50); enterUf2Dfu(); } }
    else if (cmdN < sizeof cmd - 1) cmd[cmdN++] = ch;
  }
  // On USB with no dongle: still report every 30 s, to this serial port only
  static uint32_t batLocalMs = 0;
  if (Serial && !linkReady() && millis() - batLocalMs >= 30000) {
    batLocalMs = millis();
    uint16_t mv = readBatMv(); uint32_t usb = 0; sd_power_usbregstatus_get(&usb);
    Serial.printf("battery %u mV (no link), charging %u, usb %u\n", mv, digitalRead(23) == LOW, (unsigned)(usb & 1));
  }

  if (tail == head) { delay(recording ? 1 : 10); return; }   // idle: wake 100x/s, not 1000x
  if (streaming && slotBlock[tail] >= clipStartBlock) sendBlock(ring[tail], slotBlock[tail]);
  tail = (tail + 1) % SLOTS;    // settle blocks, and blocks with no link, are just discarded
}
