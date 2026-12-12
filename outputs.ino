// ---- Output scheduler (one coil at a time) ----
//
// Safety: the end of every coil pulse is driven by a one-shot esp_timer, which
// runs in its own high-priority FreeRTOS task. It does NOT depend on loop(),
// so a blocking WiFi/MQTT reconnect (or anything else that stalls loop()) can
// never leave a solenoid energised. loop() only handles the bookkeeping that
// follows (status publish, starting the next queued job).
#include <esp_timer.h>

// Hard cap on any single pulse, regardless of configuration.
static const uint32_t MAX_PULSE_MS = 500;

struct PulseJob {
  uint8_t pin;
  uint32_t durationMs;
  // Optional status publish callback context:
  enum Kind : uint8_t { TURNOUT, DECOUPLER } kind;
  uint16_t id;
  uint8_t value; // for turnout status: 0/1, for decoupler: 1
};

static const size_t PULSE_QUEUE_LEN = 16;
static PulseJob queueBuf[PULSE_QUEUE_LEN];
static size_t qHead = 0, qTail = 0;

static bool pulsing = false;
static PulseJob current;
static uint32_t pulseEndMs = 0;

static esp_timer_handle_t pulseTimer = nullptr;
static const uint8_t NO_PIN = 0xFF;
static volatile uint8_t activePin = NO_PIN;   // pin the timer must switch off
static volatile bool pulseDone = false;       // set by timer, consumed by loop()

// Runs in the esp_timer task, independent of loop().
static void pulseTimerCb(void*) {
  uint8_t pin = activePin;
  if (pin != NO_PIN) {
    digitalWrite(pin, LOW);
    activePin = NO_PIN;
  }
  pulseDone = true;
}

static bool queueEmpty() { return qHead == qTail; }
static bool queueFull()  { return ((qTail + 1) % PULSE_QUEUE_LEN) == qHead; }

static bool enqueueJob(const PulseJob& j) {
  if (queueFull()) return false;
  queueBuf[qTail] = j;
  qTail = (qTail + 1) % PULSE_QUEUE_LEN;
  return true;
}

static bool dequeueJob(PulseJob& out) {
  if (queueEmpty()) return false;
  out = queueBuf[qHead];
  qHead = (qHead + 1) % PULSE_QUEUE_LEN;
  return true;
}

// These are implemented in mqtt.ino:
void publishTurnoutStatus(uint16_t id, uint8_t value, bool retained);
void publishDecouplerPulse(uint16_t id);

// Lookup helpers over your “maps”
static TurnoutCfg* findTurnout(uint16_t id) {
  for (size_t i = 0; i < TURNOUT_COUNT; i++) {
    if (TURNOUTS[i].id == id) return &TURNOUTS[i];
  }
  return nullptr;
}
static DecouplerCfg* findDecoupler(uint16_t id) {
  for (size_t i = 0; i < DECOUPLER_COUNT; i++) {
    if (DECOUPLERS[i].id == id) return &DECOUPLERS[i];
  }
  return nullptr;
}

void setupOutputs() {
  // Init turnout pins
  for (size_t i = 0; i < TURNOUT_COUNT; i++) {
    pinMode(TURNOUTS[i].pinStraight, OUTPUT);
    pinMode(TURNOUTS[i].pinTurn, OUTPUT);
    digitalWrite(TURNOUTS[i].pinStraight, LOW);
    digitalWrite(TURNOUTS[i].pinTurn, LOW);
  }
  // Init decoupler pins
  for (size_t i = 0; i < DECOUPLER_COUNT; i++) {
    pinMode(DECOUPLERS[i].pin, OUTPUT);
    digitalWrite(DECOUPLERS[i].pin, LOW);
  }

  const esp_timer_create_args_t args = {
    .callback = &pulseTimerCb,
    .arg = nullptr,
    .dispatch_method = ESP_TIMER_TASK,
    .name = "coil_pulse",
  };
  if (esp_timer_create(&args, &pulseTimer) != ESP_OK) {
    pulseTimer = nullptr;
    Serial.println("FATAL: could not create pulse timer, outputs disabled");
  }
}

void allOutputsOff() {
  // Immediately shut down any active coil
  if (pulseTimer) esp_timer_stop(pulseTimer);
  activePin = NO_PIN;
  pulseDone = false;
  for (size_t i = 0; i < TURNOUT_COUNT; i++) {
    digitalWrite(TURNOUTS[i].pinStraight, LOW);
    digitalWrite(TURNOUTS[i].pinTurn, LOW);
  }
  for (size_t i = 0; i < DECOUPLER_COUNT; i++) {
    digitalWrite(DECOUPLERS[i].pin, LOW);
  }
  pulsing = false;
  qHead = qTail = 0;
}

bool requestTurnoutPulse(uint16_t id, uint8_t dir01) {
  TurnoutCfg* t = findTurnout(id);
  if (!t) return false;

  PulseJob j;
  j.kind = PulseJob::TURNOUT;
  j.id = id;
  j.value = dir01 ? 1 : 0;
  j.durationMs = TURNOUT_PULSE_MS;
  j.pin = (dir01 == 0) ? t->pinStraight : t->pinTurn;

  return enqueueJob(j);
}

// Is a pulse on this pin running or waiting in the queue?
static bool pinBusy(uint8_t pin) {
  if (pulsing && current.pin == pin) return true;
  for (size_t i = qHead; i != qTail; i = (i + 1) % PULSE_QUEUE_LEN) {
    if (queueBuf[i].pin == pin) return true;
  }
  return false;
}

bool requestDecouplerPulse(uint16_t id) {
  DecouplerCfg* d = findDecoupler(id);
  if (!d) return false;

  // Ganged decouplers share a pin: a pulse already on its way fires this one
  // too (and reports it), so "fire all" is one pulse, not three back to back.
  if (pinBusy(d->pin)) return true;

  PulseJob j;
  j.kind = PulseJob::DECOUPLER;
  j.id = id;
  j.value = 1;
  j.durationMs = DECOUPLER_PULSE_MS;
  j.pin = d->pin;

  return enqueueJob(j);
}

void handleOutputs() {
  const uint32_t now = millis();

  if (pulsing) {
    // Normal path: the timer has already switched the coil off.
    // Backstop: if the timer somehow did not fire, force it off here too.
    bool overdue = (int32_t)(now - pulseEndMs) >= (int32_t)MAX_PULSE_MS;
    if (!pulseDone && !overdue) return;

    if (overdue && !pulseDone) {
      if (pulseTimer) esp_timer_stop(pulseTimer);
      activePin = NO_PIN;
      Serial.println("WARN: pulse timer overdue, forcing coil off");
    }
    digitalWrite(current.pin, LOW); // idempotent
    pulsing = false;
    pulseDone = false;

    // Publish status after pulse completes
    if (current.kind == PulseJob::TURNOUT) {
      publishTurnoutStatus(current.id, current.value, /*retained=*/true);
    } else {
      // Report every decoupler on this pin: ganged ones fired with it.
      for (size_t i = 0; i < DECOUPLER_COUNT; i++) {
        if (DECOUPLERS[i].pin == current.pin) publishDecouplerPulse(DECOUPLERS[i].id); // non-retained
      }
    }
    return;
  }

  // Never energise a coil if we cannot guarantee it gets switched off.
  if (!pulseTimer) return;

  // If idle, start next job
  PulseJob next;
  if (dequeueJob(next)) {
    current = next;

    // Hard safety: never allow absurdly long pulses
    uint32_t d = current.durationMs;
    if (d > MAX_PULSE_MS) d = MAX_PULSE_MS;

    pulseDone = false;
    activePin = current.pin;
    digitalWrite(current.pin, HIGH);
    if (esp_timer_start_once(pulseTimer, (uint64_t)d * 1000ULL) != ESP_OK) {
      digitalWrite(current.pin, LOW);
      activePin = NO_PIN;
      Serial.println("Pulse timer start failed, job dropped");
      return;
    }
    pulseEndMs = now + d;
    pulsing = true;
    Serial.printf("Pulse %s %u on GPIO %u, %u ms\n",
                  current.kind == PulseJob::TURNOUT ? "turnout" : "decoupler",
                  (unsigned)current.id, (unsigned)current.pin, (unsigned)d);
  }
}
