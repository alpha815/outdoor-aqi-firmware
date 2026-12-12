#include <unity.h>
#include <vector>

#include "PmsParser.h"

namespace
{
  // Build a valid 32-byte PMS5003 frame from 12 data values (+ version/error).
  std::vector<uint8_t> makeFrame(const uint16_t v[12], uint8_t version = 0x97, uint8_t err = 0)
  {
    std::vector<uint8_t> f = {0x42, 0x4D, 0x00, 28};
    for (int i = 0; i < 12; i++)
    {
      f.push_back(v[i] >> 8);
      f.push_back(v[i] & 0xFF);
    }
    f.push_back(version);
    f.push_back(err);
    uint16_t sum = 0;
    for (uint8_t b : f)
      sum += b;
    f.push_back(sum >> 8);
    f.push_back(sum & 0xFF);
    return f;
  }

  const uint16_t kVals[12] = {13, 33, 47, 12, 31, 44, 4120, 1190, 210, 18, 4, 1};

  int feedAll(PmsParser &p, const std::vector<uint8_t> &bytes, PmsFrame &out)
  {
    int frames = 0;
    for (uint8_t b : bytes)
      if (p.feed(b, out))
        frames++;
    return frames;
  }
}

void setUp() {}
void tearDown() {}

void test_valid_frame_decodes_all_fields()
{
  PmsParser p;
  PmsFrame f = {};
  TEST_ASSERT_EQUAL(1, feedAll(p, makeFrame(kVals, 0x97, 0x02), f));
  for (int i = 0; i < 12; i++)
    TEST_ASSERT_EQUAL_UINT16(kVals[i], f.*PmsFrame::kValues[i]);
  TEST_ASSERT_EQUAL_UINT16(31, f.pm25_atm);
  TEST_ASSERT_EQUAL_UINT16(4120, f.n03);
  TEST_ASSERT_EQUAL_UINT8(0x97, f.version);
  TEST_ASSERT_EQUAL_UINT8(0x02, f.errorCode);
  TEST_ASSERT_EQUAL_UINT32(1, p.stats().frames);
}

void test_checksum_error_rejected_and_parser_recovers()
{
  PmsParser p;
  PmsFrame f;
  auto bad = makeFrame(kVals);
  bad[10] ^= 0x01;
  TEST_ASSERT_EQUAL(0, feedAll(p, bad, f));
  TEST_ASSERT_EQUAL_UINT32(1, p.stats().checksumErrors);
  TEST_ASSERT_EQUAL(1, feedAll(p, makeFrame(kVals), f));
}

void test_resyncs_after_garbage_and_double_start_byte()
{
  PmsParser p;
  PmsFrame f;
  std::vector<uint8_t> s = {0x00, 0xFF, 0x4D, 0x42, 0x42}; // junk, then 0x42 0x42 before 0x4D
  auto fr = makeFrame(kVals);
  s.insert(s.end(), fr.begin() + 1, fr.end()); // frame continues from 0x4D
  TEST_ASSERT_EQUAL(1, feedAll(p, s, f));
  TEST_ASSERT_EQUAL_UINT16(44, f.pm10_atm);
}

void test_wrong_length_rejected()
{
  PmsParser p;
  PmsFrame f;
  auto fr = makeFrame(kVals);
  fr[3] = 20; // PMS3003-style length
  TEST_ASSERT_EQUAL(0, feedAll(p, fr, f));
  TEST_ASSERT_EQUAL_UINT32(1, p.stats().lengthErrors);
}

void test_back_to_back_frames()
{
  PmsParser p;
  PmsFrame f;
  auto a = makeFrame(kVals);
  auto s = a;
  s.insert(s.end(), a.begin(), a.end());
  s.insert(s.end(), a.begin(), a.end());
  TEST_ASSERT_EQUAL(3, feedAll(p, s, f));
}

void test_averager_rounds_to_nearest()
{
  PmsAverager avg;
  PmsFrame a = {}, b = {};
  a.pm25_atm = 10;
  b.pm25_atm = 11; // mean 10.5 → 11
  a.n03 = 100;
  b.n03 = 103; // mean 101.5 → 102
  avg.add(a);
  avg.add(b);
  PmsFrame m = avg.mean();
  TEST_ASSERT_EQUAL_UINT16(2, avg.count());
  TEST_ASSERT_EQUAL_UINT16(11, m.pm25_atm);
  TEST_ASSERT_EQUAL_UINT16(102, m.n03);
  avg.reset();
  TEST_ASSERT_EQUAL_UINT16(0, avg.count());
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_valid_frame_decodes_all_fields);
  RUN_TEST(test_checksum_error_rejected_and_parser_recovers);
  RUN_TEST(test_resyncs_after_garbage_and_double_start_byte);
  RUN_TEST(test_wrong_length_rejected);
  RUN_TEST(test_back_to_back_frames);
  RUN_TEST(test_averager_rounds_to_nearest);
  return UNITY_END();
}
