#include <RF24.h>
#include <Servo.h>
#include <SPI.h>

const uint8_t NRF_CE_PIN = 7;
const uint8_t NRF_CSN_PIN = 8;
const uint8_t STEERING_SERVO_PIN = 9;
const uint8_t THROTTLE_SERVO_PIN = 10;
const uint8_t STATUS_LED_PIN = 6;
const uint8_t RF_CHANNEL = 64;
const int SERVO_MIN_US = 500;
const int SERVO_MAX_US = 2500;
const int SERVO_NEUTRAL_US = 1500;
const unsigned long RADIO_TIMEOUT_MS = 500;
const unsigned long SERIAL_INTERVAL_MS = 500;
const uint64_t RADIO_PIPE = 0xF0F0F0F0E1LL;

struct ControlPacket {
  uint16_t steeringPulse;
  uint16_t throttlePulse;
  uint8_t sequence;
};

RF24 radio(NRF_CE_PIN, NRF_CSN_PIN);
Servo steeringServo;
Servo throttleServo;

unsigned long lastPacketMs = 0;
unsigned long lastSerialMs = 0;
unsigned long lastRadioCheckMs = 0;
unsigned long lastLedToggleMs = 0;
bool ledState = false;
ControlPacket command = {SERVO_NEUTRAL_US, SERVO_NEUTRAL_US, 0};
bool radioReady = false;

bool validPacket(const ControlPacket &packet) {
  return packet.steeringPulse >= SERVO_MIN_US &&
         packet.steeringPulse <= SERVO_MAX_US &&
         packet.throttlePulse >= SERVO_MIN_US &&
         packet.throttlePulse <= SERVO_MAX_US;
}

void applyNeutral() {
  steeringServo.writeMicroseconds(SERVO_NEUTRAL_US);
  throttleServo.writeMicroseconds(SERVO_NEUTRAL_US);
}

void updateStatusLed(bool linked, unsigned long now) {
  const unsigned long interval = linked ? 1000 : 100;

  if (now - lastLedToggleMs >= interval) {
    lastLedToggleMs = now;
    ledState = !ledState;
    digitalWrite(STATUS_LED_PIN, ledState ? HIGH : LOW);
  }
}

bool initializeRadio() {
  if (!radio.begin()) {
    return false;
  }

  radio.setPALevel(RF24_PA_LOW);
  radio.setDataRate(RF24_250KBPS);
  radio.setChannel(RF_CHANNEL);
  radio.openReadingPipe(1, RADIO_PIPE);
  radio.startListening();
  return true;
}

void setup() {
  Serial.begin(115200);
  SPI.begin();
  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, LOW);

  steeringServo.attach(STEERING_SERVO_PIN);
  throttleServo.attach(THROTTLE_SERVO_PIN);
  applyNeutral();

  radioReady = initializeRadio();
  if (!radioReady) {
    Serial.println("NRF24 absente; vérification automatique...");
    return;
  }

  Serial.println("NRF24 récepteur prêt.");
}

void loop() {
  const unsigned long now = millis();

  if (!radioReady) {
    applyNeutral();
    updateStatusLed(false, now);

    if (now - lastRadioCheckMs >= 1000) {
      lastRadioCheckMs = now;
      radioReady = initializeRadio();
      Serial.println(
          radioReady ? "NRF24 détecté. Récepteur prêt."
                     : "NRF24 non détecté - test suivant dans 1 s");
    }
    return;
  }

  if (radio.available()) {
    ControlPacket received;
    radio.read(&received, sizeof(received));

    if (validPacket(received)) {
      command = received;
      lastPacketMs = millis();
    }
  }

  if (now - lastPacketMs > RADIO_TIMEOUT_MS) {
    applyNeutral();
  } else {
    steeringServo.writeMicroseconds(command.steeringPulse);
    throttleServo.writeMicroseconds(command.throttlePulse);
  }

  updateStatusLed(now - lastPacketMs <= RADIO_TIMEOUT_MS, now);

  if (now - lastSerialMs >= SERIAL_INTERVAL_MS) {
    lastSerialMs = now;
    Serial.print("Direction: ");
    Serial.print(command.steeringPulse);
    Serial.print(" us | Acceleration: ");
    Serial.print(command.throttlePulse);
    Serial.print(" us | Liaison: ");
    Serial.println(now - lastPacketMs <= RADIO_TIMEOUT_MS ? "OK" : "PERDUE");
  }
}
