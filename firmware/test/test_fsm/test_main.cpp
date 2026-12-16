// Host-native logic tests for MinerPodFSM. Run with `pio test -e native`
// -- no hardware required.
#include <string.h>
#include <unity.h>
#include "MinerPodFSM.h"
#include "MinerPodTelemetry.h"
#include "MinerPodClock.h"
#include "MinerPodGroundLink.h"

void setUp(void) {}
void tearDown(void) {}

static void test_idle_to_anchoring_on_dispatch(void) {
  MinerPodFSM fsm;
  fsm.begin(0);
  TEST_ASSERT_EQUAL(Idle, fsm.state());

  MinerPodSensors s;
  fsm.update(s, 10);
  TEST_ASSERT_EQUAL(Idle, fsm.state());

  s.dispatchReceived = true;
  fsm.update(s, 20);
  TEST_ASSERT_EQUAL(Anchoring, fsm.state());
}

static void test_full_happy_path(void) {
  MinerPodFSM fsm;
  fsm.begin(0);
  MinerPodSensors s;

  s.dispatchReceived = true;
  fsm.update(s, 0);
  TEST_ASSERT_EQUAL(Anchoring, fsm.state());

  s.anchorConfirmed = true;
  fsm.update(s, 10);
  TEST_ASSERT_EQUAL(ContainmentDeploy, fsm.state());

  // Only one of three seal sensors -- should NOT be enough to proceed.
  s.sealSensor1 = true;
  fsm.update(s, 20);
  TEST_ASSERT_EQUAL(ContainmentDeploy, fsm.state());

  // Two of three -- 2-of-3 voting passes.
  s.sealSensor2 = true;
  fsm.update(s, 30);
  TEST_ASSERT_EQUAL(Drilling, fsm.state());

  s.materialCollected = true;
  fsm.update(s, 40);
  TEST_ASSERT_EQUAL(Crushing, fsm.state());

  s.crushComplete = true;
  fsm.update(s, 50);
  TEST_ASSERT_EQUAL(Refining, fsm.state());

  s.refineComplete = true;
  fsm.update(s, 60);
  TEST_ASSERT_EQUAL(Transfer, fsm.state());

  s.transferConfirmed = true;
  fsm.update(s, 70);
  TEST_ASSERT_EQUAL(Idle, fsm.state());
}

static void test_single_seal_sensor_never_gates_drilling_alone(void) {
  MinerPodFSM fsm;
  fsm.begin(0);
  MinerPodSensors s;
  s.dispatchReceived = true;
  fsm.update(s, 0);
  s.anchorConfirmed = true;
  fsm.update(s, 10);
  TEST_ASSERT_EQUAL(ContainmentDeploy, fsm.state());

  // Cycle through each single sensor alone -- none should be sufficient.
  s.sealSensor1 = true;
  fsm.update(s, 20);
  TEST_ASSERT_EQUAL(ContainmentDeploy, fsm.state());
  s.sealSensor1 = false;

  s.sealSensor2 = true;
  fsm.update(s, 30);
  TEST_ASSERT_EQUAL(ContainmentDeploy, fsm.state());
  s.sealSensor2 = false;

  s.sealSensor3 = true;
  fsm.update(s, 40);
  TEST_ASSERT_EQUAL(ContainmentDeploy, fsm.state());
}

static void test_fault_preempts_and_is_sticky(void) {
  MinerPodFSM fsm;
  fsm.begin(0);
  MinerPodSensors s;
  s.dispatchReceived = true;
  fsm.update(s, 0);
  TEST_ASSERT_EQUAL(Anchoring, fsm.state());

  s.faultDetected = true;
  fsm.update(s, 10);
  TEST_ASSERT_EQUAL(Fault, fsm.state());

  s.faultDetected = false;
  s.anchorConfirmed = true;
  fsm.update(s, 20);
  TEST_ASSERT_EQUAL(Fault, fsm.state());
}

static void test_ack_reason_follows_state(void) {
  TEST_ASSERT_NULL(minerPodAckReason(Idle));
  TEST_ASSERT_EQUAL_STRING("busy", minerPodAckReason(Drilling));
  TEST_ASSERT_EQUAL_STRING("busy", minerPodAckReason(Transfer));
  TEST_ASSERT_EQUAL_STRING("safe-mode", minerPodAckReason(Fault));
}

static void test_status_json_nominal(void) {
  char buf[512];
  const size_t n = minerPodStatusJson(buf, sizeof buf, "M1", 7, "2026-11-21T12:00:00Z",
                                      Drilling, "NEA", true);
  TEST_ASSERT_EQUAL(strlen(buf), n);
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"kind\":\"status\""));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"seq\":7"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"mode\":\"nominal\""));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"phase\":\"Drilling\""));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"link\":\"connected\""));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"zone\":\"NEA\""));
}

static void test_status_json_fault_is_safe_and_autonomous(void) {
  char buf[512];
  minerPodStatusJson(buf, sizeof buf, "M1", 8, "2026-11-21T12:00:01Z", Fault, "belt", false);
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"mode\":\"safe\""));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"link\":\"autonomous\""));
}

static void test_status_json_reports_truncation(void) {
  char buf[16];
  TEST_ASSERT_EQUAL(0, minerPodStatusJson(buf, sizeof buf, "M1", 1, "2026-11-21T12:00:00Z",
                                          Idle, "NEA", true));
  TEST_ASSERT_EQUAL('\0', buf[0]);
}

// ---- UTC clock and OTF-1 timestamps ----

static void test_timestamp_epoch_and_canonical_millis(void) {
  char buf[32];
  TEST_ASSERT_EQUAL(20, minerPodFormatTimestamp(buf, sizeof buf, 0, 0));
  TEST_ASSERT_EQUAL_STRING("1970-01-01T00:00:00Z", buf);
  // .mmm appears only when the milliseconds are not zero.
  minerPodFormatTimestamp(buf, sizeof buf, 1763726400UL, 50);
  TEST_ASSERT_EQUAL_STRING("2025-11-21T12:00:00.050Z", buf);
}

static void test_timestamp_calendar_edges(void) {
  char buf[32];
  minerPodFormatTimestamp(buf, sizeof buf, 951782400UL, 0);  // leap day
  TEST_ASSERT_EQUAL_STRING("2000-02-29T00:00:00Z", buf);
  minerPodFormatTimestamp(buf, sizeof buf, 1798761599UL, 999);  // last instant of 2026
  TEST_ASSERT_EQUAL_STRING("2026-12-31T23:59:59.999Z", buf);
  minerPodFormatTimestamp(buf, sizeof buf, 4107542400UL, 0);  // 2100 is not a leap year
  TEST_ASSERT_EQUAL_STRING("2100-03-01T00:00:00Z", buf);
  // The largest second count still has a four-digit year.
  minerPodFormatTimestamp(buf, sizeof buf, 0xFFFFFFFFUL, 0);
  TEST_ASSERT_EQUAL_STRING("2106-02-07T06:28:15Z", buf);
}

static void test_timestamp_rejects_bad_input(void) {
  char buf[32];
  TEST_ASSERT_EQUAL(0, minerPodFormatTimestamp(buf, sizeof buf, 0, 1000));
  TEST_ASSERT_EQUAL('\0', buf[0]);
  char small[20];  // one byte short of "1970-01-01T00:00:00Z" plus NUL
  TEST_ASSERT_EQUAL(0, minerPodFormatTimestamp(small, sizeof small, 0, 0));
  TEST_ASSERT_EQUAL('\0', small[0]);
}

static void test_clock_unsynced_until_told(void) {
  MinerPodClock clock;
  uint32_t sec = 0;
  uint16_t ms = 0;
  TEST_ASSERT_FALSE(clock.synced());
  TEST_ASSERT_FALSE(clock.now(1234, sec, ms));
  clock.sync(1765900000UL, 1000);
  TEST_ASSERT_TRUE(clock.now(3500, sec, ms));
  TEST_ASSERT_EQUAL(1765900002UL, sec);
  TEST_ASSERT_EQUAL(500, ms);
}

static void test_clock_survives_millis_wrap(void) {
  MinerPodClock clock;
  clock.sync(1765900000UL, 0xFFFFFC18UL);  // 1000 ms before millis() wraps
  clock.advance(0xFFFFFFFFUL);
  clock.advance(1500);  // millis() has wrapped
  uint32_t sec = 0;
  uint16_t ms = 0;
  TEST_ASSERT_TRUE(clock.now(1500, sec, ms));
  TEST_ASSERT_EQUAL(1765900002UL, sec);
  TEST_ASSERT_EQUAL(500, ms);
}

static void test_clock_refuses_to_wrap_past_2106(void) {
  MinerPodClock clock;
  clock.sync(0xFFFFFFFEUL, 0);
  uint32_t sec = 0;
  uint16_t ms = 0;
  TEST_ASSERT_TRUE(clock.now(1999, sec, ms));
  TEST_ASSERT_EQUAL(0xFFFFFFFFUL, sec);
  TEST_ASSERT_FALSE(clock.now(2000, sec, ms));
  clock.advance(2000);
  TEST_ASSERT_FALSE(clock.synced());
}

// ---- Ground-link commands ----

static MinerPodCommand feedLine(MinerPodGroundLink& link, const char* text) {
  MinerPodCommand last;
  for (const char* p = text; *p != '\0'; ++p) {
    const MinerPodCommand cmd = link.feed(*p);
    if (cmd.kind != MinerPodCmdNone) last = cmd;
  }
  return last;
}

static void test_ground_link_time_command(void) {
  MinerPodGroundLink link;
  const MinerPodCommand cmd = feedLine(link, "TIME 1765900000\r\n");
  TEST_ASSERT_EQUAL(MinerPodCmdTime, cmd.kind);
  TEST_ASSERT_EQUAL(1765900000UL, cmd.value);
  // The \n after \r is a blank line, ignored rather than reported.
  TEST_ASSERT_EQUAL(MinerPodCmdTime, feedLine(link, "TIME 4294967295\n").kind);
}

static void test_ground_link_rejects_bad_lines(void) {
  MinerPodGroundLink link;
  TEST_ASSERT_EQUAL(MinerPodCmdInvalid, feedLine(link, "TIME\n").kind);
  TEST_ASSERT_EQUAL(MinerPodCmdInvalid, feedLine(link, "TIME \n").kind);
  TEST_ASSERT_EQUAL(MinerPodCmdInvalid, feedLine(link, "TIME 12x\n").kind);
  TEST_ASSERT_EQUAL(MinerPodCmdInvalid, feedLine(link, "TIME -5\n").kind);
  TEST_ASSERT_EQUAL(MinerPodCmdInvalid, feedLine(link, "time 5\n").kind);
  TEST_ASSERT_EQUAL(MinerPodCmdInvalid, feedLine(link, "TIME 4294967296\n").kind);  // past 2106
  TEST_ASSERT_EQUAL(MinerPodCmdInvalid, feedLine(link, "RESET\n").kind);
  // An overlong line is dropped whole, and the next line still parses.
  TEST_ASSERT_EQUAL(MinerPodCmdInvalid, feedLine(link, "TIME 000000000000000000001765900000\n").kind);
  TEST_ASSERT_EQUAL(MinerPodCmdTime, feedLine(link, "TIME 7\n").kind);
}

// ---- Status cadence ----

static void test_status_schedule(void) {
  MinerPodStatusSchedule schedule(5000);
  TEST_ASSERT_TRUE(schedule.due(Idle, 0));  // nothing sent yet
  schedule.markSent(Idle, 0);
  TEST_ASSERT_FALSE(schedule.due(Idle, 4999));
  TEST_ASSERT_TRUE(schedule.due(Anchoring, 100));  // a state change goes out at once
  TEST_ASSERT_TRUE(schedule.due(Idle, 5000));
  schedule.markSent(Idle, 0xFFFFF000UL);
  TEST_ASSERT_FALSE(schedule.due(Idle, 100));  // 4196 ms later, across the wrap
  TEST_ASSERT_TRUE(schedule.due(Idle, 1000));
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_ack_reason_follows_state);
  RUN_TEST(test_status_json_nominal);
  RUN_TEST(test_status_json_fault_is_safe_and_autonomous);
  RUN_TEST(test_status_json_reports_truncation);
  RUN_TEST(test_idle_to_anchoring_on_dispatch);
  RUN_TEST(test_full_happy_path);
  RUN_TEST(test_single_seal_sensor_never_gates_drilling_alone);
  RUN_TEST(test_fault_preempts_and_is_sticky);
  RUN_TEST(test_timestamp_epoch_and_canonical_millis);
  RUN_TEST(test_timestamp_calendar_edges);
  RUN_TEST(test_timestamp_rejects_bad_input);
  RUN_TEST(test_clock_unsynced_until_told);
  RUN_TEST(test_clock_survives_millis_wrap);
  RUN_TEST(test_clock_refuses_to_wrap_past_2106);
  RUN_TEST(test_ground_link_time_command);
  RUN_TEST(test_ground_link_rejects_bad_lines);
  RUN_TEST(test_status_schedule);
  return UNITY_END();
}
