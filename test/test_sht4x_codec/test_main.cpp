#include <unity.h>

#include "Sht4xCodec.h"

void setUp() {}
void tearDown() {}

void test_crc_datasheet_vector()
{
  const uint8_t d[2] = {0xBE, 0xEF}; // Sensirion example: CRC(0xBEEF) = 0x92
  TEST_ASSERT_EQUAL_HEX8(0x92, sht4x::crc8(d, 2));
}

void test_conversion_endpoints()
{
  TEST_ASSERT_FLOAT_WITHIN(0.001f, -45.0f, sht4x::rawToCelsius(0));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 130.0f, sht4x::rawToCelsius(0xFFFF));
  // RH = -6 + 125·S/65535, cropped to 0..100
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, sht4x::rawToHumidity(0));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, sht4x::rawToHumidity(0xFFFF));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 56.5f, sht4x::rawToHumidity(32768)); // -6 + 62.5
}

void test_decode_words_checks_both_crcs()
{
  uint8_t buf[6] = {0x66, 0x66, 0, 0x80, 0x00, 0};
  buf[2] = sht4x::crc8(&buf[0], 2);
  buf[5] = sht4x::crc8(&buf[3], 2);
  uint16_t t, rh;
  TEST_ASSERT_TRUE(sht4x::decodeWords(buf, t, rh));
  TEST_ASSERT_EQUAL_HEX16(0x6666, t);
  TEST_ASSERT_EQUAL_HEX16(0x8000, rh);

  buf[5] ^= 0xFF;
  TEST_ASSERT_FALSE(sht4x::decodeWords(buf, t, rh));
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_crc_datasheet_vector);
  RUN_TEST(test_conversion_endpoints);
  RUN_TEST(test_decode_words_checks_both_crcs);
  return UNITY_END();
}
