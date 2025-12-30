/*********************************************************
MPR121 con DOS sensores + DEBOUNCING + RECONEXIÓN + VALORES
+ TUNING PARA MAYOR SENSIBILIDAD (overlay policarbonato 6mm)
Sensores: 0x5A y 0x5B

MODO DEBUG vs MODO MIDI:
- USE_MIDI = 0  => Serial debug 115200 + prints + deltas
- USE_MIDI = 1  => NO debug prints, envía MIDI NoteOn/NoteOff (MIDI.h)
**********************************************************/

// ======================= FLAG PRINCIPAL =======================
#define USE_MIDI 1   // <-- 0 = debug serial, 1 = MIDI (sin debug)
// =============================================================

// --- I2C / MPR121 ---
#include <Wire.h>
#include <Adafruit_MPR121.h>

#ifndef _BV
#define _BV(bit) (1 << (bit))
#endif

// --- MIDI (solo si USE_MIDI=1) ---
#if USE_MIDI
  #include <MIDI.h>
  MIDI_CREATE_DEFAULT_INSTANCE();

  // ====== CONFIG MIDI ======
  const uint8_t MIDI_CH   = 1;     // 1..16 (la librería usa 1..16)
  const uint8_t MIDI_VEL  = 100;   // velocity NoteOn
  const uint8_t NOTE_BASE = 36;    // C2 (ej: 36) -> ajusta a gusto
  // Mapeo de notas:
  // Sensor 1: NOTE_BASE + 0..11
  // Sensor 2: NOTE_BASE + 12..23
  inline uint8_t noteFor(uint8_t sensorIndex, uint8_t electrode) {
    return (uint8_t)(NOTE_BASE + sensorIndex * 12 + electrode);
  }
#endif

// ======================= OBJETOS MPR121 =======================
Adafruit_MPR121 cap1 = Adafruit_MPR121();
Adafruit_MPR121 cap2 = Adafruit_MPR121();

bool sensorInitialized[2] = {false, false};

uint16_t lasttouched1 = 0;
uint16_t currtouched1 = 0;
uint16_t lasttouched2 = 0;
uint16_t currtouched2 = 0;

unsigned long lastInitAttemptTime[2] = {0, 0};
const unsigned long initAttemptInterval = 5000;

uint8_t sensorAddresses[2] = {0x5A, 0x5B};

// Debounce de eventos (software): NO es el debounce interno del MPR121
const unsigned long debounceDelay = 40;

// Debug de valores (solo en modo debug)
#if !USE_MIDI
unsigned long lastValuePrintTime = 0;
const unsigned long valuePrintInterval = 100;
#endif

// ---- TUNING SENSIBILIDAD ----
// Umbrales del MPR121 (esto SI afecta cap.touched())
const uint8_t TOUCH_TH   = 3;  // más bajo = más sensible (ojo con ruido)
const uint8_t RELEASE_TH = 1;

// CDC global (CONFIG1). Default lib = 0x10 (~16uA). Subir = más sensibilidad.
const uint8_t GLOBAL_CDC = 0x30; // 0x20 (más seguro) / 0x30 (más fuerte)

// CDT global (0x6C..0x72). Subir = más sensibilidad, más lento, puede subir ruido.
// 0x44 = CDT 4, 0x66 = CDT 6, 0x77 = CDT 7 (agresivo)
const uint8_t CDT_PAIR = 0x77;

// Autoconfig: para overlays gruesos suele ser mejor fijar parámetros.
// Opción: calibrar breve y luego apagar (lock)
const bool USE_AUTOCONFIG_BRIEF = true;   // true = on ~300ms y luego off
const bool KEEP_AUTOCONFIG_ON   = false;  // si true, lo deja prendido (no recomendado aquí)

// Debug de deltas: umbral para imprimir actividad (NO afecta touches)
#if !USE_MIDI
const int16_t DELTA_PRINT_TH = 25;
#endif

// ======================= ESTADO TOUCH POR SENSOR =======================
struct TouchState {
  unsigned long touchStartTime[12]; // cuando empezó el touch (para debounce)
  bool isTouchValid[12];            // touch validado (pasó debounce)
  bool touchActive[12];             // estado lógico “activo” (ya disparó ON)
};

TouchState touchStates[2];

// ======================= PROTOTIPOS =======================
void initializeSensor(Adafruit_MPR121 &sensor, uint8_t address, uint8_t index);
bool isSensorConnected(uint8_t address);
void attemptReinitialize(Adafruit_MPR121 &sensor, uint8_t address, uint8_t index);
void applySensitivityTuning(Adafruit_MPR121 &sensor);

void processTouches(uint16_t currtouched,
                    uint16_t &lasttouched,
                    uint8_t sensorNumHuman,   // 1 o 2 (para debug humano)
                    uint8_t sensorIndex,      // 0 o 1 (para arrays)
                    unsigned long currentTime);

#if !USE_MIDI
void dump_regs(Adafruit_MPR121 &sensor, int sensorNum);
void printActiveSensorValuesBuffered(Adafruit_MPR121 &sensor, uint8_t sensorNum);
#endif

// ======================= SETUP =======================
void setup() {
  delay(1000);

#if USE_MIDI
  // En HIDUINO / mocolufa normalmente se usa Serial a 31250 para “MIDI bridge”.
  // Importante: NO imprimimos nada por Serial en modo MIDI.
  Serial.begin(31250);
  MIDI.begin(MIDI_CHANNEL_OMNI); // o MIDI.begin(MIDI_CH) si quieres solo uno
#else
  Serial.begin(115200);
  while (!Serial) {}
  Serial.println("MPR121 Test - DOS SENSORES + SENSITIVITY TUNING (6mm PC)");
  Serial.println("Modo: DEBUG SERIAL (115200)");
#endif

  Wire.begin();
  Wire.setClock(100000);
  delay(100);

  // Inicializa ambos sensores
  initializeSensor(cap1, sensorAddresses[0], 0);
  initializeSensor(cap2, sensorAddresses[1], 1);

  // Inicializa estado interno de debounce/touch
  for (int s = 0; s < 2; s++) {
    for (int i = 0; i < 12; i++) {
      touchStates[s].touchStartTime[i] = 0;
      touchStates[s].isTouchValid[i]   = false;
      touchStates[s].touchActive[i]    = false;
    }
  }

#if !USE_MIDI
  Serial.println("\n=== REGISTROS DESPUÉS DE TUNING ===");
  if (sensorInitialized[0]) dump_regs(cap1, 1);
  if (sensorInitialized[1]) dump_regs(cap2, 2);

  Serial.println("\n=== MONITOREANDO ===");
  Serial.println("Touches: >>> Sx-y TOUCHED / RELEASED");
  Serial.println("Deltas:  Sx | CHy:delta (positivo = toque)\n");
#endif
}

// ======================= LOOP =======================
void loop() {
  unsigned long currentTime = millis();

  // -------- SENSOR 1 --------
  if (sensorInitialized[0]) {
    if (isSensorConnected(sensorAddresses[0])) {
      currtouched1 = cap1.touched();
      processTouches(currtouched1, lasttouched1, 1, 0, currentTime);
    } else {
#if !USE_MIDI
      Serial.println("¡Sensor 1 desconectado!");
#endif
      sensorInitialized[0] = false;
    }
  } else {
    attemptReinitialize(cap1, sensorAddresses[0], 0);
  }

  // -------- SENSOR 2 --------
  if (sensorInitialized[1]) {
    if (isSensorConnected(sensorAddresses[1])) {
      currtouched2 = cap2.touched();
      processTouches(currtouched2, lasttouched2, 2, 1, currentTime);
    } else {
#if !USE_MIDI
      Serial.println("¡Sensor 2 desconectado!");
#endif
      sensorInitialized[1] = false;
    }
  } else {
    attemptReinitialize(cap2, sensorAddresses[1], 1);
  }

#if !USE_MIDI
  // En modo debug, imprimimos deltas cada cierto tiempo (solo si hay actividad)
  if (currentTime - lastValuePrintTime >= valuePrintInterval) {
    if (sensorInitialized[0]) printActiveSensorValuesBuffered(cap1, 1);
    if (sensorInitialized[1]) printActiveSensorValuesBuffered(cap2, 2);
    lastValuePrintTime = currentTime;
  }
#endif

  delay(10);
}

// ======================= TOUCH PROCESS =======================
void processTouches(uint16_t currtouched,
                    uint16_t &lasttouched,
                    uint8_t sensorNumHuman,
                    uint8_t sensorIndex,
                    unsigned long currentTime) {

  for (uint8_t i = 0; i < 12; i++) {
    bool currTouch = currtouched & _BV(i);
    bool lastTouch = lasttouched & _BV(i);

    // ---- Caso: está tocando ahora ----
    if (currTouch) {
      // flanco de subida físico (recién tocó)
      if (!lastTouch) {
        touchStates[sensorIndex].touchStartTime[i] = currentTime;
        touchStates[sensorIndex].isTouchValid[i]   = false;
        // NOTA: no apagamos touchActive acá, porque aún no validó debounce
      }

      // Si todavía no validó, chequeamos debounce
      if (!touchStates[sensorIndex].isTouchValid[i]) {
        if (currentTime - touchStates[sensorIndex].touchStartTime[i] >= debounceDelay) {
          touchStates[sensorIndex].isTouchValid[i] = true;

          // Disparar “touch ON” una sola vez
          if (!touchStates[sensorIndex].touchActive[i]) {
            touchStates[sensorIndex].touchActive[i] = true;

#if USE_MIDI
            // NOTE ON
            uint8_t note = noteFor(sensorIndex, i);
            MIDI.sendNoteOn(note, MIDI_VEL, MIDI_CH);
#else
            Serial.print(">>> S");
            Serial.print(sensorNumHuman);
            Serial.print("-");
            Serial.print(i);
            Serial.println(" TOUCHED <<<");
#endif
          }
        }
      }

      // Si ya era válido y activo, no hacemos nada (evita repetición)
    }

    // ---- Caso: NO está tocando ahora ----
    else {
      // Si estaba “activo”, entonces es un release lógico
      if (touchStates[sensorIndex].touchActive[i]) {
        touchStates[sensorIndex].touchActive[i] = false;

#if USE_MIDI
        // NOTE OFF
        uint8_t note = noteFor(sensorIndex, i);
        MIDI.sendNoteOff(note, 0, MIDI_CH);
#else
        Serial.print(">>> S");
        Serial.print(sensorNumHuman);
        Serial.print("-");
        Serial.print(i);
        Serial.println(" RELEASED <<<");
#endif
      }

      // Reset debounce tracking
      touchStates[sensorIndex].touchStartTime[i] = 0;
      touchStates[sensorIndex].isTouchValid[i]   = false;
    }
  }

  lasttouched = currtouched;
}

// ======================= INIT / RECONNECT =======================
void initializeSensor(Adafruit_MPR121 &sensor, uint8_t address, uint8_t index) {
#if !USE_MIDI
  Serial.print("\n--- Inicializando SENSOR ");
  Serial.print(index + 1);
  Serial.print(" (0x");
  Serial.print(address, HEX);
  Serial.println(") ---");
#endif

  if (sensor.begin(address)) {
    // begin() escribe defaults; luego aplicamos tuning
    applySensitivityTuning(sensor);

    sensorInitialized[index] = true;

#if !USE_MIDI
    Serial.print("Sensor ");
    Serial.print(index + 1);
    Serial.println(" OK!");
#endif

    lastInitAttemptTime[index] = millis();
  } else {
    sensorInitialized[index] = false;

#if !USE_MIDI
    Serial.print("ERROR: Sensor ");
    Serial.print(index + 1);
    Serial.println(" no encontrado!");
#endif

    lastInitAttemptTime[index] = millis();
  }
}

bool isSensorConnected(uint8_t address) {
  // Ping simple: leer ECR (0x5E)
  Wire.beginTransmission(address);
  Wire.write(0x5E);
  if (Wire.endTransmission(false) != 0) return false;

  if (Wire.requestFrom(address, (uint8_t)1) < 1) return false;
  (void)Wire.read();
  return true;
}

void attemptReinitialize(Adafruit_MPR121 &sensor, uint8_t address, uint8_t index) {
  unsigned long currentTime = millis();
  if (currentTime - lastInitAttemptTime[index] >= initAttemptInterval) {
#if !USE_MIDI
    Serial.print("Intentando reconectar sensor ");
    Serial.print(index + 1);
    Serial.println("...");
#endif
    initializeSensor(sensor, address, index);
    lastInitAttemptTime[index] = currentTime;
  }
}

// ======================= TUNING SENSIBILIDAD =======================
void applySensitivityTuning(Adafruit_MPR121 &sensor) {
  // 0) parar autoconfig antes de tocar registros
  sensor.setAutoconfig(false);

  // 1) thresholds (por chip)
  sensor.setThresholds(TOUCH_TH, RELEASE_TH);

  // 2) CDC global (CONFIG1)
  sensor.writeRegister(MPR121_CONFIG1, GLOBAL_CDC);

  // 3) CDT para todos los pares
  for (uint8_t r = 0x6C; r <= 0x72; r++) {
    sensor.writeRegister(r, CDT_PAIR);
  }

  // 4) opcional: autoconfig breve y lock
  if (USE_AUTOCONFIG_BRIEF) {
    sensor.setAutoconfig(true);
    delay(300);
    if (!KEEP_AUTOCONFIG_ON) sensor.setAutoconfig(false);
  }

  // 5) asegurar apagado (si así lo quieres)
  if (!KEEP_AUTOCONFIG_ON) sensor.setAutoconfig(false);

#if !USE_MIDI
  // 6) proof/readback (solo debug)
  Serial.print("CONFIG1 (CDC) = 0x");
  Serial.println(sensor.readRegister8(MPR121_CONFIG1), HEX);

  Serial.print("CDT regs 0x6C..0x72: ");
  for (uint8_t r = 0x6C; r <= 0x72; r++) {
    Serial.print("0x");
    Serial.print(sensor.readRegister8(r), HEX);
    Serial.print(" ");
  }
  Serial.println();

  Serial.print("TH0 touch/release = ");
  Serial.print(sensor.readRegister8(MPR121_TOUCHTH_0));
  Serial.print("/");
  Serial.println(sensor.readRegister8(MPR121_RELEASETH_0));
#endif
}

// ======================= DEBUG HELPERS (solo debug) =======================
#if !USE_MIDI

void dump_regs(Adafruit_MPR121 &sensor, int sensorNum) {
  Serial.print("======== SENSOR ");
  Serial.print(sensorNum);
  Serial.println(" ========");
  Serial.println("CHAN 00 01 02 03 04 05 06 07 08 09 10 11");
  Serial.println("     -- -- -- -- -- -- -- -- -- -- -- --");

  Serial.print("CDC: ");
  for (int chan = 0; chan < 12; chan++) {
    uint8_t reg = sensor.readRegister8(0x5F + chan);
    if (reg < 10) Serial.print(" ");
    Serial.print(reg);
    Serial.print(" ");
  }
  Serial.println();

  Serial.print("CDT: ");
  for (int chan = 0; chan < 6; chan++) {
    uint8_t reg = sensor.readRegister8(0x6C + chan);
    uint8_t cdtx = reg & 0b111;
    uint8_t cdty = (reg >> 4) & 0b111;
    if (cdtx < 10) Serial.print(" ");
    Serial.print(cdtx);
    Serial.print(" ");
    if (cdty < 10) Serial.print(" ");
    Serial.print(cdty);
    Serial.print(" ");
  }
  Serial.println();
  Serial.println("========================================");
}

// Versión "buffered" sin String: imprime solo si hay actividad
void printActiveSensorValuesBuffered(Adafruit_MPR121 &sensor, uint8_t sensorNum) {
  bool hasActivity = false;

  char buf[160];
  int pos = 0;

  pos += snprintf(buf + pos, sizeof(buf) - pos, "S%d | ", sensorNum);

  for (uint8_t i = 0; i < 12; i++) {
    uint16_t filtered = sensor.filteredData(i);
    uint16_t baseline = sensor.baselineData(i);
    int16_t delta = (int16_t)filtered - (int16_t)baseline;

    if (delta > DELTA_PRINT_TH) {
      pos += snprintf(buf + pos, sizeof(buf) - pos, "CH%d:%d ", i, delta);
      hasActivity = true;
      if (pos >= (int)sizeof(buf) - 1) break;
    }
  }

  if (hasActivity) {
    Serial.println(buf);
  }
}

#endif
