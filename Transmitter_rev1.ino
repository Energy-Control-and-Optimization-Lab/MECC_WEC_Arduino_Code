// RFM95W Transmitter
// April 2026

#include <SPI.h>
#include <RH_RF95.h>
#include <math.h>

#define LED_BUILTIN 2
#define BUTTON_PIN  0

#define RFM95_CS   33
#define RFM95_INT  27
#define RFM95_RST  13

#define RF95_FREQ 915.0

const float R_FIXED = 5100.0;
const float V_IN    = 3.3;
const int   ADC_PIN = 34;

const float A = 1.009249522e-3;
const float B = 2.378405444e-4;
const float C = 2.019202697e-7;

const int PIN_VOLTAGE = 35;
const int PIN_CURRENT = 32;
const int N = 2500;

const float VREF    = 3.3;
const float ADC_RES = 4095.0;
const float ACS_SENS = 0.185;
const float V_ATTEN  = 2.0;
const float R_LOAD   = 10.0;

float V_BIAS_I = 2.500;
float V_BIAS_V = 1.650;

RH_RF95 rf95(RFM95_CS, RFM95_INT);

struct TxData {
  float temperature;
  bool  buttonPressed;
  float Vrms;
  float I_ohm;
  float P;
};

float readTempF() {
  int raw = analogRead(ADC_PIN);
  float v_out = (raw / 4095.0) * V_IN;
  float R_th = R_FIXED * (v_out / (V_IN - v_out));
  float lnR = log(R_th);
  float T_kelvin = 1.0 / (A + B*lnR + C*lnR*lnR*lnR);
  return (T_kelvin * 9.0/5.0) - 459.67;
}

void calibrateOffsets() {
  Serial.println();
  Serial.println(">> CALIBRATION: disconnect the load (open circuit)");
  Serial.println("   Waiting 3 seconds...");
  delay(3000);

  long sumI = 0, sumV = 0;
  for (int i = 0; i < 1000; i++) {
    sumI += analogRead(PIN_CURRENT);
    sumV += analogRead(PIN_VOLTAGE);
    delay(1);
  }

  V_BIAS_I = (sumI / 1000.0) * VREF / ADC_RES;
  V_BIAS_V = (sumV / 1000.0) * VREF / ADC_RES;

  Serial.print("   Current offset: "); Serial.println(V_BIAS_I, 4);
  Serial.print("   Voltage offset: "); Serial.println(V_BIAS_V, 4);
  Serial.println(">> Reconnect the load. Starting in 3 seconds...");
  delay(3000);
}

void measureElectrical(float &Vrms, float &I_ohm, float &P) {
  float sumV2 = 0.0;
  float sumI2 = 0.0;
  float sumP  = 0.0;

  for (int n = 0; n < N; n++) {
    float pinV = analogRead(PIN_VOLTAGE) * VREF / ADC_RES;
    float pinI = analogRead(PIN_CURRENT) * VREF / ADC_RES;

    float v = (pinV - V_BIAS_V) * V_ATTEN;
    float i = (pinI - V_BIAS_I) / ACS_SENS;

    sumV2 += v * v;
    sumI2 += i * i;
    sumP  += v * i;

    delayMicroseconds(400);
  }

  Vrms  = sqrt(sumV2 / N);
  I_ohm = Vrms / R_LOAD;
  P     = sumP / N;
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(RFM95_RST, OUTPUT);
  digitalWrite(RFM95_RST, HIGH);

  Serial.begin(115200);
  while (!Serial) delay(1);
  delay(100);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  digitalWrite(RFM95_RST, LOW);
  delay(10);
  digitalWrite(RFM95_RST, HIGH);
  delay(10);

  while (!rf95.init()) {
    Serial.println("LoRa radio init failed");
    while (1);
  }
  Serial.println("LoRa radio init OK!");

  if (!rf95.setFrequency(RF95_FREQ)) {
    Serial.println("setFrequency failed");
    while (1);
  }
  Serial.print("Set Freq to: "); Serial.println(RF95_FREQ);

  rf95.setTxPower(23, false);

  calibrateOffsets();
}

void loop() {
  TxData data;

  measureElectrical(data.Vrms, data.I_ohm, data.P);

  data.temperature   = readTempF();
  data.buttonPressed = !digitalRead(BUTTON_PIN);

  digitalWrite(LED_BUILTIN, data.buttonPressed);

  rf95.send((uint8_t*)&data, sizeof(data));
  rf95.waitPacketSent();

  Serial.print("Temp: ");   Serial.print(data.temperature);
  Serial.print(" F  Btn: "); Serial.print(data.buttonPressed);
  Serial.print("  Vrms: "); Serial.print(data.Vrms, 3);
  Serial.print("  I_ohm: ");Serial.print(data.I_ohm, 3);
  Serial.print("  P: ");    Serial.println(data.P, 4);
}