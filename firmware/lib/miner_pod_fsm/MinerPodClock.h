#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// UTC wall clock for the mining pod, kept from millis() after a sync.
//
// The pod has no RTC. Every OTF-1 packet needs a real RFC 3339 timestamp,
// and a coordinator orders a source's packets by timestamp before seq, so a
// made-up time (say, 1970 plus uptime) would make a pod's reports sort as
// older than everything it sent before a reboot. So the pod reports nothing
// until it has been told the time once (see MinerPodGroundLink.h), and from
// then on counts forward from that sync on its own.
//
// Header-only and integer-only: every value is an explicitly sized type,
// because int is 16 bits on the Uno.
class MinerPodClock {
 public:
  // Sets the clock: unixSeconds is UTC seconds since 1970-01-01 at the
  // moment millis() read nowMillis.
  void sync(uint32_t unixSeconds, uint32_t nowMillis) {
    isSynced = true;
    baseSeconds = unixSeconds;
    baseMillis = nowMillis;
  }

  bool synced() const { return isSynced; }

  // Folds the whole seconds elapsed since the base into it. millis() wraps
  // every ~49.7 days; calling this from loop() keeps the elapsed interval
  // short, so the wrap never matters. If the seconds counter itself would
  // overflow (in the year 2106), the clock drops back to unsynced rather
  // than wrap to 1970.
  void advance(uint32_t nowMillis) {
    if (!isSynced) return;
    const uint32_t elapsed = nowMillis - baseMillis;
    const uint32_t whole = elapsed / 1000UL;
    if (whole == 0) return;
    if (whole > 0xFFFFFFFFUL - baseSeconds) {
      isSynced = false;
      return;
    }
    baseSeconds += whole;
    baseMillis += whole * 1000UL;
  }

  // The current UTC time. Returns false while unsynced.
  bool now(uint32_t nowMillis, uint32_t& unixSeconds, uint16_t& millisPart) const {
    if (!isSynced) return false;
    const uint32_t elapsed = nowMillis - baseMillis;
    const uint32_t whole = elapsed / 1000UL;
    if (whole > 0xFFFFFFFFUL - baseSeconds) return false;
    unixSeconds = baseSeconds + whole;
    millisPart = (uint16_t)(elapsed % 1000UL);
    return true;
  }

 private:
  bool isSynced = false;
  uint32_t baseSeconds = 0;
  uint32_t baseMillis = 0;
};

// Writes unixSeconds + millisPart as an OTF-1 timestamp in its canonical
// form (telemetry-protocol docs/canonical-form.md): UTC with a trailing Z,
// and ".mmm" only when the milliseconds are not zero.
//
// A uint32_t second count ends in 2106, so the year always has four digits;
// the year-10000 edge that telemetry-protocol now refuses cannot be reached
// from here.
//
// Returns the number of bytes written (excluding the NUL), or 0 if
// millisPart is 1000 or more or the text did not fit in cap (buf is then
// left NUL-terminated and empty).
inline size_t minerPodFormatTimestamp(char* buf, size_t cap, uint32_t unixSeconds,
                                      uint16_t millisPart) {
  if (buf == nullptr || cap == 0) return 0;
  if (millisPart >= 1000) {
    buf[0] = '\0';
    return 0;
  }
  const uint32_t days = unixSeconds / 86400UL;
  const uint32_t secOfDay = unixSeconds % 86400UL;

  // Days since 1970-01-01 to a proleptic-Gregorian date (H. Hinnant's
  // civil_from_days), unsigned because the date is never before 1970.
  const uint32_t z = days + 719468UL;
  const uint32_t era = z / 146097UL;
  const uint32_t doe = z - era * 146097UL;
  const uint32_t yoe = (doe - doe / 1460UL + doe / 36524UL - doe / 146096UL) / 365UL;
  const uint32_t doy = doe - (365UL * yoe + yoe / 4UL - yoe / 100UL);
  const uint32_t mp = (5UL * doy + 2UL) / 153UL;
  const uint32_t day = doy - (153UL * mp + 2UL) / 5UL + 1UL;
  const uint32_t month = mp < 10UL ? mp + 3UL : mp - 9UL;
  const uint32_t year = yoe + era * 400UL + (month <= 2UL ? 1UL : 0UL);

  const unsigned long hh = secOfDay / 3600UL;
  const unsigned long mm = (secOfDay % 3600UL) / 60UL;
  const unsigned long ss = secOfDay % 60UL;

  int n;
  if (millisPart == 0) {
    n = snprintf(buf, cap, "%04lu-%02lu-%02luT%02lu:%02lu:%02luZ", (unsigned long)year,
                 (unsigned long)month, (unsigned long)day, hh, mm, ss);
  } else {
    n = snprintf(buf, cap, "%04lu-%02lu-%02luT%02lu:%02lu:%02lu.%03uZ", (unsigned long)year,
                 (unsigned long)month, (unsigned long)day, hh, mm, ss, (unsigned)millisPart);
  }
  if (n < 0 || (size_t)n >= cap) {
    buf[0] = '\0';
    return 0;
  }
  return (size_t)n;
}
