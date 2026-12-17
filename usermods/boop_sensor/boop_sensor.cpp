#include "wled.h"
#include "boop_trigger.h"

/*
 * Boop sensor: tap the lamp to switch it on/off, change the pattern or load a preset.
 *
 * For bare 2-leg spring shock switches (SW-18010P / SW-18020P style). WLED's own button code drops
 * presses shorter than 50 ms and these contacts often last well under 0.1 ms, so this usermod counts
 * edges in an interrupt instead. The rules for "one boop" are in boop_trigger.h.
 *
 * Two inputs are watched at the same time, so the sensor works in either place on the Newsheen puck:
 *   back pads   GPIO2 (02 CHG_CNTRL) and the GND pad next to it. Leaves J3 free for I2S mic and amp.
 *   J3 header   GPIO35 and GPIO36. GPIO36 is driven low as the ground leg. Fine next to an I2S mic,
 *               whose SEL pin wants GPIO36 low too, but not next to an amp on GPIO35/36.
 *
 * Try the action without a sensor: send {"boop":{"test":true}} to /json/state or over USB serial.
 */

#ifndef BOOP_PIN
  #define BOOP_PIN 2
#endif
#ifndef BOOP_HEADER_PIN
  #define BOOP_HEADER_PIN 35
#endif
#ifndef BOOP_HEADER_GND_PIN
  #define BOOP_HEADER_GND_PIN 36
#endif

class BoopSensorUsermod : public Usermod {
  private:
    enum Action : uint8_t { ACT_TOGGLE = 0, ACT_NEXT_PATTERN = 1, ACT_PRESET = 2 };
    enum Input : uint8_t { IN_BACK = 0, IN_HEADER = 1, INPUTS = 2 };

    static volatile uint32_t edges[INPUTS];
    static void IRAM_ATTR onEdge(void* counter) {
      volatile uint32_t* c = static_cast<volatile uint32_t*>(counter);
      *c = *c + 1;
    }

    bool     enabled   = true;
    uint8_t  action    = ACT_TOGGLE;
    uint8_t  preset    = 1;
    int8_t   pin[INPUTS] = {BOOP_PIN, BOOP_HEADER_PIN};
    int8_t   headerGnd = BOOP_HEADER_GND_PIN;

    bool     initDone = false;
    bool     active[INPUTS] = {false, false};  // pin is ours and its interrupt is on
    bool     gndActive = false;
    uint32_t seen[INPUTS] = {0, 0};
    uint32_t boops = 0;
    bool     testBoop = false;
    BoopTrigger trigger;

    static const char _name[];

    void attachPins() {
      if (!enabled) return;
      // The ground leg first: without it the header input cannot work.
      if (pin[IN_HEADER] >= 0 && headerGnd >= 0 && PinManager::allocatePin(headerGnd, true, PinOwner::UM_Unspecified)) {
        gndActive = true;
        pinMode(headerGnd, OUTPUT);
        digitalWrite(headerGnd, LOW);
      }
      for (unsigned i = 0; i < INPUTS; i++) {
        if (pin[i] < 0 || (i == IN_HEADER && headerGnd >= 0 && !gndActive)) continue;
        if (!PinManager::allocatePin(pin[i], false, PinOwner::UM_Unspecified)) continue;
        active[i] = true;
        pinMode(pin[i], INPUT_PULLUP);
        delayMicroseconds(50);
        seen[i] = edges[i];
        attachInterruptArg(digitalPinToInterrupt(pin[i]), onEdge, (void*)&edges[i], CHANGE);
      }
      trigger.begin(millis());
    }

    void detachPins() {
      for (unsigned i = 0; i < INPUTS; i++) {
        if (!active[i]) continue;
        detachInterrupt(digitalPinToInterrupt(pin[i]));
        pinMode(pin[i], INPUT);
        PinManager::deallocatePin(pin[i], PinOwner::UM_Unspecified);
        active[i] = false;
      }
      if (gndActive) {
        bool release = true;
        #ifdef WLED_I2S_SEL_GND
        if (headerGnd == WLED_I2S_SEL_GND) release = false;  // an I2S mic's SEL pin needs it low as well
        #endif
        if (release) pinMode(headerGnd, INPUT);
        PinManager::deallocatePin(headerGnd, PinOwner::UM_Unspecified);
        gndActive = false;
      }
    }

    // Skip placeholders, patterns that stay dark without sound, and 2D-only ones.
    // Effect data looks like "Name@sliders;colors;palette;flags;defaults".
    static bool goodPattern(uint8_t fx) {
      if (fx == FX_MODE_COPY) return false;  // mirrors another segment, so a lamp with one segment looks dead
      char data[256];
      strncpy_P(data, strip.getModeData(fx), sizeof(data) - 1);
      data[sizeof(data) - 1] = '\0';
      if (strncmp(data, "RSVD", 4) == 0) return false;
      const char* p = strchr(data, '@');
      for (unsigned i = 0; p && i < 3; i++) { p = strchr(p, ';'); if (p) p++; }
      if (!p) return true;  // no flags given = plain 1D pattern
      bool flat = false, matrix = false;
      for (; *p && *p != ';'; p++) {
        if (*p == 'v' || *p == 'f') return false;
        if (*p == '0' || *p == '1') flat = true;
        if (*p == '2') matrix = true;
      }
      return flat || !matrix;
    }

    void nextPattern() {
      const unsigned count = strip.getModeCount();
      unsigned fx = strip.getFirstSelectedSeg().mode;
      for (unsigned tries = 0; tries < count; tries++) {
        fx = (fx + 1) % count;
        if (goodPattern(fx)) break;
      }
      for (unsigned i = 0; i < strip.getSegmentsNum(); i++) {
        Segment& seg = strip.getSegment(i);
        if (seg.isActive() && seg.isSelected()) seg.setMode(fx, true);
      }
      stateChanged = true;
      stateUpdated(CALL_MODE_BUTTON);
    }

    void boop() {
      boops++;
      switch (action) {
        case ACT_PRESET:
          applyPreset(preset, CALL_MODE_BUTTON_PRESET);
          break;
        case ACT_NEXT_PATTERN:
          if (bri) { nextPattern(); break; }
          // fall through: a boop on a dark lamp only wakes it
        default:
          toggleOnOff();
          stateUpdated(CALL_MODE_BUTTON);
      }
    }

    String describe(unsigned i) const {
      if (pin[i] < 0) return F("not used");
      if (!active[i]) return F("pin busy");
      String s = digitalRead(pin[i]) ? F("open, ") : F("closed, ");
      s += edges[i];
      s += F(" edges");
      return s;
    }

  public:
    void setup() override {
      attachPins();
      initDone = true;
    }

    void loop() override {
      if (testBoop) { testBoop = false; boop(); }
      if (!enabled) return;
      uint32_t fresh = 0;
      for (unsigned i = 0; i < INPUTS; i++) {
        if (!active[i]) continue;
        const uint32_t e = edges[i];
        fresh += e - seen[i];
        seen[i] = e;
      }
      if (trigger.update(millis(), fresh)) boop();
    }

    void addToJsonInfo(JsonObject& root) override {
      JsonObject user = root["u"];
      if (user.isNull()) user = root.createNestedObject("u");
      JsonArray n = user.createNestedArray(F("Boops"));
      if (!enabled) { n.add(F("sensor off")); return; }
      n.add(boops);
      n.add(F(" since start"));
      user.createNestedArray(F("Boop, back pads")).add(describe(IN_BACK));
      user.createNestedArray(F("Boop, J3 header")).add(describe(IN_HEADER));
    }

    void readFromJsonState(JsonObject& root) override {
      JsonObject b = root[F("boop")];
      if (!b.isNull() && (b[F("test")] | false)) testBoop = true;  // handled in loop()
    }

    void addToConfig(JsonObject& root) override {
      JsonObject top = root.createNestedObject(FPSTR(_name));
      top[F("enabled")]           = enabled;
      top[F("action")]            = action;
      top[F("preset")]            = preset;
      top[F("pause-ms")]          = trigger.lockoutMs;
      top[F("min-edges")]         = trigger.minEdges;
      top[F("back-pin")]          = pin[IN_BACK];
      top[F("header-pin")]        = pin[IN_HEADER];
      top[F("header-ground-pin")] = headerGnd;
    }

    bool readFromConfig(JsonObject& root) override {
      JsonObject top = root[FPSTR(_name)];
      if (initDone) detachPins();
      bool ok = !top.isNull();
      ok &= getJsonValue(top[F("enabled")], enabled);
      ok &= getJsonValue(top[F("action")], action);
      ok &= getJsonValue(top[F("preset")], preset);
      ok &= getJsonValue(top[F("pause-ms")], trigger.lockoutMs);
      ok &= getJsonValue(top[F("min-edges")], trigger.minEdges);
      ok &= getJsonValue(top[F("back-pin")], pin[IN_BACK]);
      ok &= getJsonValue(top[F("header-pin")], pin[IN_HEADER]);
      ok &= getJsonValue(top[F("header-ground-pin")], headerGnd);
      if (action > ACT_PRESET) action = ACT_TOGGLE;
      if (trigger.minEdges < 1) trigger.minEdges = 1;
      if (trigger.lockoutMs < 300) trigger.lockoutMs = 300;
      if (trigger.lockoutMs > 60000) trigger.lockoutMs = 60000;
      if (initDone) attachPins();
      return ok;
    }

    void appendConfigData(Print& out) override {
      out.print(F("dd=addDropdown('BoopSensor','action');"
                  "addOption(dd,'On / off',0);addOption(dd,'Next pattern',1);addOption(dd,'Load preset',2);"
                  "addInfo('BoopSensor:preset',1,'used by Load preset');"
                  "addInfo('BoopSensor:pause-ms',1,'ignore the sensor this long after a boop');"
                  "addInfo('BoopSensor:min-edges',1,'lower = more sensitive, 3 fits most');"
                  "addInfo('BoopSensor:header-ground-pin',1,'driven low, ground leg of the sensor');"));
    }

    uint16_t getId() override { return USERMOD_ID_UNSPECIFIED; }
};

volatile uint32_t BoopSensorUsermod::edges[BoopSensorUsermod::INPUTS] = {0, 0};
const char BoopSensorUsermod::_name[] PROGMEM = "BoopSensor";

static BoopSensorUsermod boop_sensor;
REGISTER_USERMOD(boop_sensor);
