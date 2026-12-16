// Whisper Ring dongle: USB microphone (UAC2, 16 kHz mono 16-bit) and USB keyboard, next to the USB serial port.
// Needs USB audio switched on in the core: sh firmware/usb_audio_patch.sh (once per Mac).
//
// The keyboard holds the chosen key while the ring's button is held (or taps it at start and end, for
// Claude Code's /voice tap). The mic plays the ring's audio, LEAD ms late: Claude Code only starts recording
// once it sees a held key repeat, so the first words would be lost; the key goes down at once, the audio
// follows LEAD ms later, and the key comes up only when that delayed audio has all played.
#pragma once
#include <Adafruit_TinyUSB.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
using namespace Adafruit_LittleFS_Namespace;

// ---- settings, kept in flash ----
struct KeySetting { uint8_t magic, mod, code, mode; uint16_t lead_ms, enter_ms; };   // mode 0 hold, 1 tap;
                                                                     // enter_ms > 0: press Enter that long after the clip ends
const uint8_t KEY_MAGIC = 0x5A;
KeySetting keyset = {KEY_MAGIC, 0, HID_KEY_SPACE, 0, 400, 0};             // default: hold Space, 400 ms lead, no Enter
const char *KEY_FILE = "/ringkey";

void loadSettings() {
  InternalFS.begin();
  File f(InternalFS);
  if (f.open(KEY_FILE, FILE_O_READ)) {
    KeySetting k = {};
    int n = f.read(&k, sizeof k);                    // 6 bytes = saved before enter_ms existed: keep it, Enter off
    if ((n == sizeof k || n == 6) && k.magic == KEY_MAGIC && k.mode <= 1 && k.lead_ms <= 2000 && k.enter_ms <= 5000) keyset = k;
    f.close();
  }
}

void saveSettings() {
  InternalFS.remove(KEY_FILE);
  File f(InternalFS);
  if (f.open(KEY_FILE, FILE_O_WRITE)) { f.write((uint8_t *)&keyset, sizeof keyset); f.close(); }
}

// ---- keyboard ----
uint8_t const hidReport[] = { TUD_HID_REPORT_DESC_KEYBOARD() };
Adafruit_USBD_HID usbHid;
bool keyHeld = false;

void sendKeys(uint8_t mod, uint8_t code) {
  uint8_t codes[6] = {code, 0, 0, 0, 0, 0};
  for (int i = 0; i < 20 && !usbHid.ready(); i++) delay(1);
  if (code || mod) usbHid.keyboardReport(0, mod, codes); else usbHid.keyboardRelease(0);
}

void tapKey() { sendKeys(keyset.mod, keyset.code); delay(25); sendKeys(0, 0); }

uint32_t enterAtMs = 0;        // when to press Enter (0 = not pending)

void keyDown() {               // the button went down on the ring
  enterAtMs = 0;               // a new clip cancels a pending Enter
  if (!TinyUSBDevice.mounted()) return;
  if (keyset.mode == 0) sendKeys(keyset.mod, keyset.code); else tapKey();
  keyHeld = true;
}

void keyUp() {                 // the delayed audio has finished playing
  if (keyHeld && TinyUSBDevice.mounted()) {
    if (keyset.mode == 0) sendKeys(0, 0); else tapKey();
    if (keyset.enter_ms) enterAtMs = (millis() + keyset.enter_ms) | 1;   // e.g. Win+H dictation: send the text
  }
  keyHeld = false;
}

void enterTick() {             // from loop: the pending Enter, once its delay is up
  if (enterAtMs && (int32_t)(millis() - enterAtMs) >= 0) {
    enterAtMs = 0;
    if (TinyUSBDevice.mounted()) { sendKeys(0, HID_KEY_ENTER); delay(25); sendKeys(0, 0); }
  }
}

// ---- audio: ring buffer from the BLE decoder (loop) to the USB audio callback ----
const uint32_t RB = 16384;                 // 1 s at 16 kHz
int16_t rb[RB];
volatile uint32_t rbW = 0, rbR = 0;        // free-running counters; one writer, one reader
volatile bool primed = false;              // playing; false while gathering the lead-in
volatile bool micOpen = false;             // the host has the mic's stream open

uint32_t rbCount() { return rbW - rbR; }

void usbPush(const int16_t *s, int n) {    // s NULL: silence
  for (int i = 0; i < n; i++) {
    if (rbCount() >= RB) rbR = rbR + 1;    // full: drop the oldest (only if the host stopped reading)
    rb[rbW % RB] = s ? s[i] : 0;
    rbW = rbW + 1;
  }
}

bool audioDrained() { return rbCount() == 0; }

// TinyUSB: one millisecond of audio (16 samples) per isochronous packet
bool tud_audio_tx_done_pre_load_cb(uint8_t rhport, uint8_t func_id, uint8_t ep_in, uint8_t cur_alt_setting) {
  (void)rhport; (void)func_id; (void)ep_in; (void)cur_alt_setting;
  int16_t out[16];
  uint32_t have = rbCount();
  if (!primed && have >= (uint32_t)keyset.lead_ms * 16 + 16) primed = true;
  if (primed && have >= 16) {
    for (int i = 0; i < 16; i++) out[i] = rb[(rbR + i) % RB];
    rbR = rbR + 16;
  } else {
    if (primed && have) { for (uint32_t i = 0; i < have; i++) out[i] = rb[(rbR + i) % RB]; rbR = rbR + have; }
    for (uint32_t i = primed ? have : 0; i < 16; i++) out[i] = 0;
    primed = false;                        // ran dry: gather a fresh lead-in before playing again
  }
  tud_audio_write((uint8_t *)out, sizeof out);
  return true;
}

// ---- TinyUSB audio control requests: entities from TUD_AUDIO_MIC_ONE_CH_DESCRIPTOR ----
const uint8_t ENT_TERM_IN = 0x01, ENT_FEATURE = 0x02, ENT_CLOCK = 0x04;
int8_t micMute = 0;
int16_t micVolume = 0;

bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *req) {
  uint8_t ctrl = TU_U16_HIGH(req->wValue), entity = TU_U16_HIGH(req->wIndex);
  if (entity == ENT_TERM_IN && ctrl == AUDIO_TE_CTRL_CONNECTOR) {
    uint8_t cluster[6] = {1, 0, 0, 0, 0, 0};          // one channel
    return tud_audio_buffer_and_schedule_control_xfer(rhport, req, cluster, sizeof cluster);
  }
  if (entity == ENT_FEATURE) {
    if (ctrl == AUDIO_FU_CTRL_MUTE) { audio_control_cur_1_t m; m.bCur = micMute; return tud_audio_buffer_and_schedule_control_xfer(rhport, req, &m, sizeof m); }
    if (ctrl == AUDIO_FU_CTRL_VOLUME) {
      if (req->bRequest == AUDIO_CS_REQ_CUR) { audio_control_cur_2_t v; v.bCur = micVolume; return tud_audio_buffer_and_schedule_control_xfer(rhport, req, &v, sizeof v); }
      if (req->bRequest == AUDIO_CS_REQ_RANGE) {
        audio_control_range_2_n_t(1) r; r.wNumSubRanges = 1;
        r.subrange[0].bMin = -90 * 256; r.subrange[0].bMax = 0; r.subrange[0].bRes = 256;
        return tud_audio_buffer_and_schedule_control_xfer(rhport, req, &r, sizeof r);
      }
    }
  }
  if (entity == ENT_CLOCK) {
    if (ctrl == AUDIO_CS_CTRL_SAM_FREQ) {
      if (req->bRequest == AUDIO_CS_REQ_CUR) { audio_control_cur_4_t f; f.bCur = 16000; return tud_audio_buffer_and_schedule_control_xfer(rhport, req, &f, sizeof f); }
      if (req->bRequest == AUDIO_CS_REQ_RANGE) {
        audio_control_range_4_n_t(1) r; r.wNumSubRanges = 1;
        r.subrange[0].bMin = 16000; r.subrange[0].bMax = 16000; r.subrange[0].bRes = 0;
        return tud_audio_buffer_and_schedule_control_xfer(rhport, req, &r, sizeof r);
      }
    }
    if (ctrl == AUDIO_CS_CTRL_CLK_VALID) { audio_control_cur_1_t v; v.bCur = 1; return tud_audio_buffer_and_schedule_control_xfer(rhport, req, &v, sizeof v); }
  }
  return false;
}

bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *req, uint8_t *buf) {
  (void)rhport;
  uint8_t ctrl = TU_U16_HIGH(req->wValue), entity = TU_U16_HIGH(req->wIndex);
  if (entity == ENT_FEATURE && ctrl == AUDIO_FU_CTRL_MUTE) { micMute = ((audio_control_cur_1_t *)buf)->bCur; return true; }
  if (entity == ENT_FEATURE && ctrl == AUDIO_FU_CTRL_VOLUME) { micVolume = ((audio_control_cur_2_t *)buf)->bCur; return true; }
  if (entity == ENT_CLOCK && ctrl == AUDIO_CS_CTRL_SAM_FREQ) return ((audio_control_cur_4_t *)buf)->bCur == 16000;
  return false;
}

bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *req) {
  (void)rhport;
  micOpen = TU_U16_LOW(req->wValue) != 0;   // alternate setting 1: streaming
  return true;
}

bool tud_audio_set_itf_close_EP_cb(uint8_t rhport, tusb_control_request_t const *req) {
  (void)rhport; (void)req;
  micOpen = false;
  return true;
}

// ---- the mic interface for the Arduino USB layer ----
class UsbMic : public Adafruit_USBD_Interface {
public:
  uint8_t *placed = NULL; uint16_t placedLen = 0;
  uint16_t getInterfaceDescriptor(uint8_t itfnum, uint8_t *buf, uint16_t bufsize) override {
    uint8_t const desc[] = { TUD_AUDIO_MIC_ONE_CH_DESCRIPTOR(itfnum, 0, 2, 16, 0x80, CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX) };
    if (!buf) return sizeof desc;
    if (bufsize < sizeof desc) return 0;
    memcpy(buf, desc, sizeof desc);
    placed = buf; placedLen = sizeof desc;
    return sizeof desc;
  }
  // The nRF52840's only isochronous endpoint is number 8; the Arduino layer numbers endpoints in order,
  // so put 8 back once it has placed the descriptor
  void fixIsoEndpoint() {
    for (uint16_t i = 0; placed && i + 3 < placedLen; i += placed[i]) {
      if (placed[i] == 0) break;
      if (placed[i + 1] == TUSB_DESC_ENDPOINT && (placed[i + 3] & 0x03) == TUSB_XFER_ISOCHRONOUS) placed[i + 2] = 0x88;
    }
  }
};
UsbMic usbMic;

bool usbBegin() {                // call first thing in setup()
  TinyUSBDevice.setManufacturerDescriptor("Whisper");
  TinyUSBDevice.setProductDescriptor("Whisper Ring");
  usbHid.setReportDescriptor(hidReport, sizeof hidReport);
  usbHid.setPollInterval(2);
  usbHid.setStringDescriptor("Whisper Ring button");
  if (!usbHid.begin()) return false;
  usbMic.setStringDescriptor("Whisper Ring");
  if (!TinyUSBDevice.addInterface(usbMic)) return false;
  usbMic.fixIsoEndpoint();
  if (TinyUSBDevice.mounted()) { TinyUSBDevice.detach(); delay(20); TinyUSBDevice.attach(); }  // show the new parts to the host
  return true;
}
