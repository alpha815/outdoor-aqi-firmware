#include <unity.h>

#include "app/AppHumidity.h"

void setUp() {}
void tearDown() {}

void test_dew_point()
{
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 9.3f, dew_point(20.0f, 50.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 12.0f, dew_point(12.0f, 100.0f)); // saturated: Td = T
  TEST_ASSERT_TRUE(dew_point(5.0f, 0.0f) < -40.0f);                  // no NaN / -inf at 0 %
}

void test_rht_correct()
{
  float t, rh;
  rht_correct(20.0f, 50.0f, 0.0f, 0.0f, &t, &rh); // no offsets: unchanged
  TEST_ASSERT_EQUAL_FLOAT(20.0f, t);
  TEST_ASSERT_EQUAL_FLOAT(50.0f, rh);

  rht_correct(22.0f, 50.0f, 2.0f, 0.0f, &t, &rh); // reads 2 °C warm: cooler air, higher RH
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 20.0f, t);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 56.5f, rh);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, dew_point(22.0f, 50.0f), dew_point(t, rh)); // same dew point

  rht_correct(20.0f, 50.0f, 0.0f, 3.0f, &t, &rh); // RH reads 3 % high
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 47.0f, rh);

  rht_correct(20.0f, 99.0f, 1.0f, -2.0f, &t, &rh); // kept within 0..100 %
  TEST_ASSERT_EQUAL_FLOAT(100.0f, rh);
  rht_correct(20.0f, 2.0f, 0.0f, 5.0f, &t, &rh);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rh);
}

void test_rh_skip_hysteresis()
{
  bool s = false; // on 95, off 92
  TEST_ASSERT_FALSE(s = rh_skip_update(s, 94.9f, 95, 92));
  TEST_ASSERT_TRUE(s = rh_skip_update(s, 95.0f, 95, 92));
  TEST_ASSERT_TRUE(s = rh_skip_update(s, 93.0f, 95, 92)); // still in the fog band
  TEST_ASSERT_TRUE(s = rh_skip_update(s, 92.1f, 95, 92));
  TEST_ASSERT_FALSE(s = rh_skip_update(s, 92.0f, 95, 92));
  TEST_ASSERT_FALSE(s = rh_skip_update(s, 94.0f, 95, 92));
}

void test_heater_timing()
{
  heater_policy_t h = {};
  // threshold 80 %, high for 1 s, repeat 5 s
  TEST_ASSERT_FALSE(heater_policy_due(&h, 85, 0, 80, 1000, 5000)); // high period starts
  TEST_ASSERT_FALSE(heater_policy_due(&h, 85, 999, 80, 1000, 5000));
  TEST_ASSERT_TRUE(heater_policy_due(&h, 85, 1000, 80, 1000, 5000));
  heater_policy_fired(&h, 1000);
  TEST_ASSERT_FALSE(heater_policy_due(&h, 85, 3000, 80, 1000, 5000)); // repeat guard
  TEST_ASSERT_TRUE(heater_policy_due(&h, 85, 6000, 80, 1000, 5000));
  heater_policy_fired(&h, 6000);

  TEST_ASSERT_FALSE(heater_policy_due(&h, 70, 7000, 80, 1000, 5000)); // drops: period resets
  TEST_ASSERT_EQUAL_UINT32(0, heater_policy_high_ms(&h, 7000));
  TEST_ASSERT_FALSE(heater_policy_due(&h, 85, 12000, 80, 1000, 5000));
  TEST_ASSERT_TRUE(heater_policy_due(&h, 85, 13000, 80, 1000, 5000));
}

void test_heater_millis_wrap()
{
  heater_policy_t h = {};
  TEST_ASSERT_FALSE(heater_policy_due(&h, 90, 0xFFFFFF00u, 80, 1000, 1000));
  TEST_ASSERT_TRUE(heater_policy_due(&h, 90, 0x00000300u, 80, 1000, 1000)); // 1024 ms later
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_dew_point);
  RUN_TEST(test_rht_correct);
  RUN_TEST(test_rh_skip_hysteresis);
  RUN_TEST(test_heater_timing);
  RUN_TEST(test_heater_millis_wrap);
  return UNITY_END();
}
