// ---- Output scheduler (one coil at a time) ----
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
}

void allOutputsOff() {
  // Immediately shut down any active coil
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

bool requestDecouplerPulse(uint16_t id) {
  DecouplerCfg* d = findDecoupler(id);
  if (!d) return false;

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
    if ((int32_t)(now - pulseEndMs) >= 0) {
      // End pulse
      digitalWrite(current.pin, LOW);
      pulsing = false;

      // Publish status after pulse completes
      if (current.kind == PulseJob::TURNOUT) {
        publishTurnoutStatus(current.id, current.value, /*retained=*/true);
      } else {
        publishDecouplerPulse(current.id); // non-retained
      }
    }
    return;
  }

  // If idle, start next job
  PulseJob next;
  if (dequeueJob(next)) {
    current = next;

    // Hard safety: never allow absurdly long pulses
    uint32_t d = current.durationMs;
    if (d > 500) d = 500;

    digitalWrite(current.pin, HIGH);
    pulseEndMs = now + d;
    pulsing = true;
  }
}
