#include <EEPROM.h>
#include <RF24.h>
#include <Servo.h>
#include <SPI.h>

const uint8_t THROTTLE_INPUT_PIN = A0;
const uint8_t STEERING_INPUT_PIN = A1;
const uint8_t STEERING_SERVO_PIN = 9;
const uint8_t THROTTLE_SERVO_PIN = 10;
const uint8_t THROTTLE_BOOST_INPUT_PIN = 4;
const uint8_t THROTTLE_BOOST_COMMON_PIN = 5;
const uint8_t STEERING_BOOST_INPUT_PIN = A2;
const uint8_t STEERING_BOOST_COMMON_PIN = A3;
const uint8_t NRF_CE_PIN = 7;
const uint8_t NRF_CSN_PIN = 8;
const uint8_t RF_CHANNEL = 64;

const bool REVERSE_STEERING = false;
const bool REVERSE_THROTTLE = false;

const int ADC_MIN = 0;
const int ADC_MAX = 1023;
const int SERVO_MIN_US = 1000;
const int SERVO_MAX_US = 2000;
const int SERVO_EXTENDED_MIN_US = 500;
const int SERVO_EXTENDED_MAX_US = 2500;
const int DEAD_ZONE = 10;

const uint8_t FILTER_SAMPLES = 8;
const unsigned long UPDATE_INTERVAL_MS = 20;
const unsigned long SERIAL_INTERVAL_MS = 500;
const int EEPROM_ADDRESS = 0;
const byte CALIBRATION_MAGIC = 0xA5;
const int CALIBRATED_BRAKE = 735;
const int CALIBRATED_NEUTRAL = 482;
const int CALIBRATED_ACCELERATION = 216;
const int THROTTLE_NEUTRAL_MIN = 460;
const int THROTTLE_NEUTRAL_MAX = 500;
const int STEERING_RIGHT_MAX = 112;
const int STEERING_NEUTRAL = 550;
const int STEERING_LEFT_MAX = 968;
const uint8_t BOOST_PERCENT = 100;
const uint64_t RADIO_PIPE = 0xF0F0F0F0E1LL;

struct ControlPacket {
  uint16_t steeringPulse;
  uint16_t throttlePulse;
  uint8_t sequence;
};

Servo steeringServo;
Servo throttleServo;
RF24 radio(NRF_CE_PIN, NRF_CSN_PIN);

unsigned long lastUpdateMs = 0;
unsigned long lastSerialMs = 0;
uint8_t radioSequence = 0;
int throttleBrake = CALIBRATED_BRAKE;
int throttleNeutral = CALIBRATED_NEUTRAL;
int throttleMaximum = CALIBRATED_ACCELERATION;
bool calibrationReady = false;
bool radioReady = false;

int readFilteredAdc(uint8_t pin) {
  long total = 0;

  for (uint8_t sample = 0; sample < FILTER_SAMPLES; ++sample) {
    total += analogRead(pin);
  }

  return total / FILTER_SAMPLES;
}

int applyServoBoost(int pulse, bool enabled) {
  if (!enabled) {
    return pulse;
  }

  const long boosted =
      1500L + ((long)(pulse - 1500) * (100 + BOOST_PERCENT)) / 100;
  return constrain(
      boosted, SERVO_EXTENDED_MIN_US, SERVO_EXTENDED_MAX_US);
}

int toServoPulse(int adcValue, bool reversed) {
  adcValue = constrain(adcValue, ADC_MIN, ADC_MAX);

  const int center = (ADC_MIN + ADC_MAX) / 2;
  if (abs(adcValue - center) <= DEAD_ZONE) {
    return 1500;
  }

  int pulse = map(adcValue, ADC_MIN, ADC_MAX, SERVO_MIN_US, SERVO_MAX_US);
  if (reversed) {
    pulse = SERVO_MIN_US + SERVO_MAX_US - pulse;
  }

  return constrain(pulse, SERVO_MIN_US, SERVO_MAX_US);
}

int steeringToServoPulse(int adcValue) {
  int pulse;

  if (abs(adcValue - STEERING_NEUTRAL) <= DEAD_ZONE) {
    pulse = 1500;
  } else if (adcValue < STEERING_NEUTRAL) {
    pulse = map(adcValue, STEERING_RIGHT_MAX, STEERING_NEUTRAL, 1000, 1500);
  } else {
    pulse = map(adcValue, STEERING_NEUTRAL, STEERING_LEFT_MAX, 1500, 2000);
  }

  if (REVERSE_STEERING) {
    pulse = SERVO_MIN_US + SERVO_MAX_US - pulse;
  }

  return constrain(pulse, SERVO_MIN_US, SERVO_MAX_US);
}

int throttleToServoPulse(int adcValue) {
  int pulse;
  if (adcValue >= THROTTLE_NEUTRAL_MIN &&
      adcValue <= THROTTLE_NEUTRAL_MAX) {
    pulse = 1500;
  } else if (adcValue > THROTTLE_NEUTRAL_MAX) {
    pulse = map(adcValue, THROTTLE_NEUTRAL_MAX, throttleBrake, 1500, 1000);
  } else {
    pulse = map(adcValue, THROTTLE_NEUTRAL_MIN, throttleMaximum, 1500, 2000);
  }

  if (REVERSE_THROTTLE) {
    pulse = SERVO_MIN_US + SERVO_MAX_US - pulse;
  }

  return constrain(pulse, SERVO_MIN_US, SERVO_MAX_US);
}

void saveCalibration() {
  EEPROM.update(EEPROM_ADDRESS, CALIBRATION_MAGIC);
  EEPROM.put(EEPROM_ADDRESS + 1, throttleBrake);
  EEPROM.put(EEPROM_ADDRESS + 1 + sizeof(throttleBrake), throttleNeutral);
  EEPROM.put(EEPROM_ADDRESS + 1 + 2 * sizeof(throttleBrake), throttleMaximum);
}

bool loadCalibration() {
  if (EEPROM.read(EEPROM_ADDRESS) != CALIBRATION_MAGIC) {
    return false;
  }

  EEPROM.get(EEPROM_ADDRESS + 1, throttleBrake);
  EEPROM.get(EEPROM_ADDRESS + 1 + sizeof(throttleBrake), throttleNeutral);
  EEPROM.get(EEPROM_ADDRESS + 1 + 2 * sizeof(throttleBrake), throttleMaximum);

  const bool brakeIsLow = throttleBrake < throttleNeutral;
  const bool maximumIsLow = throttleMaximum < throttleNeutral;
  return brakeIsLow != maximumIsLow;
}

int captureValidatedPosition(const char *label) {
  unsigned long lastDisplayMs = 0;
  Serial.println(label);
  Serial.println("Place le potentiometre puis envoie V pour valider.");

  while (true) {
    const int value = readFilteredAdc(THROTTLE_INPUT_PIN);
    const unsigned long now = millis();

    if (now - lastDisplayMs >= SERIAL_INTERVAL_MS) {
      lastDisplayMs = now;
      Serial.print("Valeur actuelle: ");
      Serial.println(value);
    }

    if (Serial.available()) {
      const char command = Serial.read();
      if (command == 'V' || command == 'v') {
        Serial.print("Valeur validée: ");
        Serial.println(value);
        while (Serial.available()) {
          Serial.read();
        }
        return value;
      }
    }

    delay(20);
  }
}

void calibrateThrottle() {
  Serial.println("CALIBRATION ACCELERATION");
  throttleBrake = captureValidatedPosition("Etape 1/3: FREIN MAX");
  throttleNeutral = captureValidatedPosition("Etape 2/3: NEUTRE");
  throttleMaximum =
      captureValidatedPosition("Etape 3/3: ACCELERATION MAX");

  const bool brakeIsLow = throttleBrake < throttleNeutral;
  const bool maximumIsLow = throttleMaximum < throttleNeutral;
  if (brakeIsLow == maximumIsLow) {
    Serial.println("Erreur: frein et acceleration doivent être de côtés opposés.");
    calibrateThrottle();
    return;
  }

  saveCalibration();
  calibrationReady = true;
  Serial.println("Calibration enregistrée en EEPROM.");
}

void setup() {
  Serial.begin(115200);
  SPI.begin();

  pinMode(THROTTLE_BOOST_INPUT_PIN, INPUT_PULLUP);
  pinMode(THROTTLE_BOOST_COMMON_PIN, OUTPUT);
  digitalWrite(THROTTLE_BOOST_COMMON_PIN, LOW);

  pinMode(STEERING_BOOST_INPUT_PIN, INPUT_PULLUP);
  pinMode(STEERING_BOOST_COMMON_PIN, OUTPUT);
  digitalWrite(STEERING_BOOST_COMMON_PIN, LOW);

  steeringServo.attach(STEERING_SERVO_PIN);
  throttleServo.attach(THROTTLE_SERVO_PIN);

  steeringServo.writeMicroseconds(1500);
  throttleServo.writeMicroseconds(1500);

  radioReady = radio.begin();
  if (radioReady) {
    radio.setPALevel(RF24_PA_LOW);
    radio.setDataRate(RF24_250KBPS);
    radio.setChannel(RF_CHANNEL);
    radio.setRetries(2, 3);
    radio.openWritingPipe(RADIO_PIPE);
    radio.stopListening();
    Serial.println("NRF24 émetteur prêt.");
  } else {
    Serial.println("Erreur: NRF24 non détecté.");
  }

  calibrationReady = loadCalibration();
  if (!calibrationReady) {
    throttleBrake = CALIBRATED_BRAKE;
    throttleNeutral = CALIBRATED_NEUTRAL;
    throttleMaximum = CALIBRATED_ACCELERATION;
    saveCalibration();
    calibrationReady = true;
    Serial.println("Calibration validée enregistrée en EEPROM.");
  } else {
    Serial.println("Calibration accélération chargée de l'EEPROM.");
    Serial.print("Frein: ");
    Serial.print(throttleBrake);
    Serial.print(" | Neutre: ");
    Serial.print(throttleNeutral);
    Serial.print(" | Maximum: ");
    Serial.println(throttleMaximum);
    Serial.println("Envoyer C pour recalibrer.");
  }
}

void loop() {
  if (Serial.available()) {
    const char command = Serial.read();
    if (command == 'C' || command == 'c') {
      calibrateThrottle();
      return;
    }
  }

  const unsigned long now = millis();
  if (now - lastUpdateMs < UPDATE_INTERVAL_MS) {
    return;
  }
  lastUpdateMs = now;

  const int steeringValue = readFilteredAdc(STEERING_INPUT_PIN);
  const int throttleValue = readFilteredAdc(THROTTLE_INPUT_PIN);
  const int steeringPulse = applyServoBoost(
      steeringToServoPulse(steeringValue),
      digitalRead(STEERING_BOOST_INPUT_PIN) == LOW);
  const int throttlePulse = applyServoBoost(
      throttleToServoPulse(throttleValue),
      digitalRead(THROTTLE_BOOST_INPUT_PIN) == LOW);

  if (now - lastSerialMs >= SERIAL_INTERVAL_MS) {
    lastSerialMs = now;
    Serial.print("Acceleration A0: ");
    Serial.print(throttleValue);
    Serial.print(" | Direction A1: ");
    Serial.println(steeringValue);
  }

  steeringServo.writeMicroseconds(steeringPulse);
  if (calibrationReady) {
    throttleServo.writeMicroseconds(throttlePulse);
  }

  if (radioReady) {
    ControlPacket packet = {
      (uint16_t)steeringPulse,
      (uint16_t)throttlePulse,
      radioSequence++
    };
    radio.write(&packet, sizeof(packet));
  }
}
