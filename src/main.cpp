
#include <Wire.h>
#include <Arduino.h>

// ---------------- Pin Configuration ----------------
#define I2C_SDA 21
#define I2C_SCL 22

#define PMS_RX 16
#define PMS_TX 17
#define PMS_SET 5

// ---------------- PMS5003 ----------------
#define PMS_BAUD 9600
#define PMS_FRAME_LEN 32

HardwareSerial PMS(2);

struct PMSData
{
  uint16_t pm1_cf1;
  uint16_t pm25_cf1;
  uint16_t pm10_cf1;

  uint16_t pm1_atm;
  uint16_t pm25_atm;
  uint16_t pm10_atm;

  uint16_t particles_03;
  uint16_t particles_05;
  uint16_t particles_10;
  uint16_t particles_25;
  uint16_t particles_50;
  uint16_t particles_100;
};

PMSData pmsData;

// ---------------- SHT4x ----------------
#define SHT4X_ADDR 0x44
#define SHT4X_CMD_MEASURE 0xFD

float temperature = 0;
float humidity = 0;

bool sht4xRead(float &temp, float &rh)
{
  Wire.beginTransmission(SHT4X_ADDR);
  Wire.write(SHT4X_CMD_MEASURE);

  if (Wire.endTransmission() != 0)
    return false;

  delay(10);

  if (Wire.requestFrom(SHT4X_ADDR, (uint8_t)6) != 6)
    return false;

  uint8_t data[6];

  for (int i = 0; i < 6; i++)
    data[i] = Wire.read();

  // CRC-8, polynomial 0x31, initial value 0xFF
  auto crc8 = [](uint8_t *buffer, uint8_t len)
  {
    uint8_t crc = 0xFF;

    for (uint8_t i = 0; i < len; i++)
    {
      crc ^= buffer[i];

      for (uint8_t bit = 0; bit < 8; bit++)
      {
        crc = (crc & 0x80)
                  ? (crc << 1) ^ 0x31
                  : crc << 1;
      }
    }

    return crc;
  };

  if (crc8(&data[0], 2) != data[2])
    return false;

  if (crc8(&data[3], 2) != data[5])
    return false;

  uint16_t rawTemp = (data[0] << 8) | data[1];
  uint16_t rawRH = (data[3] << 8) | data[4];

  temp = -45.0f + 175.0f * rawTemp / 65535.0f;
  rh = 100.0f * rawRH / 65535.0f;

  if (rh < 0)
    rh = 0;
  if (rh > 100)
    rh = 100;

  return true;
}

// ---------------- PMS5003 Frame Parser ----------------

bool pmsRead(PMSData &result)
{
  static uint8_t frame[PMS_FRAME_LEN];

  while (PMS.available() >= PMS_FRAME_LEN)
  {

    if (PMS.peek() != 0x42)
    {
      PMS.read();
      continue;
    }

    if (PMS.read() != 0x42)
      continue;

    if (PMS.read() != 0x4D)
      continue;

    frame[0] = 0x42;
    frame[1] = 0x4D;

    for (int i = 2; i < PMS_FRAME_LEN; i++)
    {
      int c = PMS.read();

      if (c < 0)
        return false;

      frame[i] = (uint8_t)c;
    }

    uint16_t frameLength = (frame[2] << 8) | frame[3];

    if (frameLength != 28)
      continue;

    uint16_t checksum = 0;

    for (int i = 0; i < 30; i++)
      checksum += frame[i];

    uint16_t receivedChecksum =
        (frame[30] << 8) | frame[31];

    if (checksum != receivedChecksum)
      continue;

    uint16_t *values = nullptr;
    (void)values;

    auto read16 = [&](int index) -> uint16_t
    {
      return ((uint16_t)frame[index] << 8) | frame[index + 1];
    };

    result.pm1_cf1 = read16(4);
    result.pm25_cf1 = read16(6);
    result.pm10_cf1 = read16(8);

    result.pm1_atm = read16(10);
    result.pm25_atm = read16(12);
    result.pm10_atm = read16(14);

    result.particles_03 = read16(16);
    result.particles_05 = read16(18);
    result.particles_10 = read16(20);
    result.particles_25 = read16(22);
    result.particles_50 = read16(24);
    result.particles_100 = read16(26);

    return true;
  }

  return false;
}

// ---------------- Setup ----------------

void setup()
{
  Serial.begin(115200);

  // I2C initialization
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(100000);

  // PMS5003 SET pin
  pinMode(PMS_SET, OUTPUT);
  digitalWrite(PMS_SET, HIGH);

  // PMS5003 UART
  PMS.begin(PMS_BAUD, SERIAL_8N1, PMS_RX, PMS_TX);

  Serial.println("\nESP32 Air Quality Monitor");
  Serial.println("-------------------------");

  Wire.beginTransmission(SHT4X_ADDR);

  if (Wire.endTransmission() == 0)
    Serial.println("SHT4x detected");
  else
    Serial.println("SHT4x NOT detected");
}

// ---------------- Main Loop ----------------

void loop()
{

  // Read SHT4x
  if (sht4xRead(temperature, humidity))
  {
    Serial.printf(
        "Temperature: %.2f C | Humidity: %.2f %%\n",
        temperature, humidity);
  }
  else
  {
    Serial.println("SHT4x read failed");
  }

  // Read PMS5003
  if (pmsRead(pmsData))
  {
    Serial.printf(
        "PM1.0: %u | PM2.5: %u | PM10: %u ug/m3\n",
        pmsData.pm1_atm,
        pmsData.pm25_atm,
        pmsData.pm10_atm);

    Serial.printf(
        "Particles/L: 0.3um=%u | 0.5um=%u | 1.0um=%u\n",
        pmsData.particles_03,
        pmsData.particles_05,
        pmsData.particles_10);
  }

  Serial.println("-------------------------");

  delay(2000);
}