#include <math.h>
#include <string.h>
#include <unity.h>

#include "app/AppAqiCodec.h"

static const aqi_tags_t TAGS = {"246f28a13c90", "roof", "0.1.0"};

static aqi_point_t sample_point(void)
{
  aqi_point_t p;
  memset(&p, 0, sizeof(p));
  p.pm_state = PM_OK;
  p.pm.pm1_cf1 = 13;
  p.pm.pm25_cf1 = 33;
  p.pm.pm10_cf1 = 47;
  p.pm.pm1_atm = 12;
  p.pm.pm25_atm = 31;
  p.pm.pm10_atm = 44;
  p.pm.n03 = 4120;
  p.pm.n05 = 1190;
  p.pm.n10 = 210;
  p.pm.n25 = 18;
  p.pm.n50 = 4;
  p.pm.n100 = 1;
  p.pm_frames = 5;
  p.rht_ok = true;
  p.t = 18.42f;
  p.rh = 71.3f;
  p.rh_hi = false;
  p.vbat = 4.113f;
  return p;
}

void setUp() {}
void tearDown() {}

void test_air_with_pm_round_trip()
{
  aqi_point_t p = sample_point();
  uint8_t rec[AQI_REC_MAX];
  size_t len = aqi_encode_air(&p, 1765530000, rec, sizeof(rec));
  TEST_ASSERT_EQUAL(37, len);

  char line[512];
  size_t n = aqi_record_to_line(rec, len, &TAGS, line, sizeof(line));
  TEST_ASSERT_TRUE(n > 0);
  TEST_ASSERT_EQUAL_STRING("air,dev=246f28a13c90,loc=roof pm1c=13i,pm25c=33i,pm10c=47i,pm1=12i,pm25=31i,pm10=44i,"
                           "n03=4120i,n05=1190i,n10=210i,n25=18i,n50=4i,n100=1i,pm_n=5i,t=18.42,rh=71.30,dp=13.13,"
                           "vbat=4.113,pm_state=\"ok\",rh_hi=false,man=false 1765530000\n",
                           line);
}

void test_air_skipped_pm_and_negative_temp()
{
  aqi_point_t p = sample_point();
  p.pm_state = PM_SKIP_RH;
  p.t = -3.5f;
  p.rh = 97.2f;
  p.rh_hi = true;
  p.manual = true;
  p.vbat = NAN;
  uint8_t rec[AQI_REC_MAX];
  size_t len = aqi_encode_air(&p, 100, rec, sizeof(rec));
  TEST_ASSERT_EQUAL(13, len);

  char line[512];
  TEST_ASSERT_TRUE(aqi_record_to_line(rec, len, &TAGS, line, sizeof(line)) > 0);
  TEST_ASSERT_NOT_NULL(strstr(line, "t=-3.50,rh=97.20,"));
  TEST_ASSERT_NOT_NULL(strstr(line, "pm_state=\"skip_rh\",rh_hi=true,man=true 100\n"));
  TEST_ASSERT_NULL(strstr(line, "pm25="));
  TEST_ASSERT_NULL(strstr(line, "vbat="));
}

void test_air_without_rht()
{
  aqi_point_t p = sample_point();
  p.rht_ok = false;
  uint8_t rec[AQI_REC_MAX];
  size_t len = aqi_encode_air(&p, 100, rec, sizeof(rec));
  char line[512];
  TEST_ASSERT_TRUE(aqi_record_to_line(rec, len, &TAGS, line, sizeof(line)) > 0);
  TEST_ASSERT_NULL(strstr(line, ",t="));
  TEST_ASSERT_NULL(strstr(line, ",rh="));
}

void test_health_round_trip()
{
  aqi_health_t h = {1765530000, -61, 142312, 118004, 86400, 12, 17};
  uint8_t rec[AQI_REC_MAX];
  size_t len = aqi_encode_health(&h, rec, sizeof(rec));
  TEST_ASSERT_EQUAL(26, len);
  char line[256];
  TEST_ASSERT_TRUE(aqi_record_to_line(rec, len, &TAGS, line, sizeof(line)) > 0);
  TEST_ASSERT_EQUAL_STRING("health,dev=246f28a13c90,loc=roof rssi=-61i,heap=142312i,heap_min=118004i,up=86400i,"
                           "cache=12i,boot=17i,fw=\"0.1.0\" 1765530000\n",
                           line);
}

void test_invalid_records_rejected()
{
  uint8_t rec[AQI_REC_MAX] = {};
  char line[256];
  TEST_ASSERT_EQUAL(0, aqi_record_to_line(rec, 0, &TAGS, line, sizeof(line)));
  rec[0] = 99;
  TEST_ASSERT_EQUAL(0, aqi_record_to_line(rec, 13, &TAGS, line, sizeof(line)));
  rec[0] = AQI_REC_AIR;
  TEST_ASSERT_EQUAL(0, aqi_record_to_line(rec, 20, &TAGS, line, sizeof(line))); // wrong length
  rec[5] = 0x00; // pm_state ok but no PM payload
  TEST_ASSERT_EQUAL(0, aqi_record_to_line(rec, 13, &TAGS, line, sizeof(line)));
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_air_with_pm_round_trip);
  RUN_TEST(test_air_skipped_pm_and_negative_temp);
  RUN_TEST(test_air_without_rht);
  RUN_TEST(test_health_round_trip);
  RUN_TEST(test_invalid_records_rejected);
  return UNITY_END();
}
