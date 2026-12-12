#pragma once
// SNTP time (UTC). The system clock keeps running across Wi-Fi outages once it has been set.
//
// Server name strings must stay valid for the program's lifetime (the SNTP client keeps the
// pointers).

#include <stdbool.h>
#include <stdint.h>

class TimeSync
{
public:
  void begin(const char *server1, const char *server2, uint32_t validAfterEpoch);

  bool valid() const;              // clock has been set
  uint32_t now() const;            // epoch seconds (0 if not valid)
  uint64_t nowMs() const;          // epoch milliseconds (0 if not valid)
  uint32_t msToEpoch(uint32_t millisValue) const; // a past/future millis() → epoch s, rounded
  uint32_t syncCount() const;      // completed SNTP syncs since boot
  uint32_t lastSyncEpoch() const;  // 0 = never

private:
  uint32_t _validAfter = 0;
};
