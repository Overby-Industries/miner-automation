#pragma once
#include <stdint.h>

// Line-based commands the pod accepts from its ground link (USB serial on
// the bench, a radio later). One command per line, ended by \n or \r:
//
//   TIME <unix seconds>   set the pod's UTC clock (see MinerPodClock.h)
//
// Feed it one received byte at a time from loop(); it never blocks and
// never allocates. Blank lines (such as the \n of a \r\n pair) are ignored.
// Anything else -- an unknown command, a malformed or out-of-range number,
// or a line too long for the buffer -- comes back as MinerPodCmdInvalid so
// the sketch can log it, and changes nothing.

enum MinerPodCommandKind : uint8_t {
  MinerPodCmdNone = 0,     // no complete line yet
  MinerPodCmdTime = 1,     // value = UTC seconds since 1970-01-01
  MinerPodCmdInvalid = 2,  // a complete line that was not a valid command
};

struct MinerPodCommand {
  MinerPodCommandKind kind = MinerPodCmdNone;
  uint32_t value = 0;
};

class MinerPodGroundLink {
 public:
  MinerPodCommand feed(char c) {
    if (c == '\n' || c == '\r') {
      MinerPodCommand cmd;
      if (overflowed) {
        cmd.kind = MinerPodCmdInvalid;
      } else if (len > 0) {
        cmd = parse();
      }
      len = 0;
      overflowed = false;
      return cmd;
    }
    if (overflowed) return MinerPodCommand();
    if (len >= kMaxLine) {
      overflowed = true;  // drop the rest of this line
      return MinerPodCommand();
    }
    line[len++] = c;
    return MinerPodCommand();
  }

 private:
  static const uint8_t kMaxLine = 24;

  MinerPodCommand parse() const {
    MinerPodCommand cmd;
    cmd.kind = MinerPodCmdInvalid;
    static const char kTime[] = "TIME ";
    const uint8_t prefix = sizeof(kTime) - 1;
    if (len <= prefix) return cmd;
    for (uint8_t i = 0; i < prefix; ++i) {
      if (line[i] != kTime[i]) return cmd;
    }
    uint32_t value = 0;
    for (uint8_t i = prefix; i < len; ++i) {
      const char ch = line[i];
      if (ch < '0' || ch > '9') return cmd;
      const uint32_t digit = (uint32_t)(ch - '0');
      if (value > (0xFFFFFFFFUL - digit) / 10UL) return cmd;  // past 2106
      value = value * 10UL + digit;
    }
    cmd.kind = MinerPodCmdTime;
    cmd.value = value;
    return cmd;
  }

  char line[kMaxLine];
  uint8_t len = 0;
  bool overflowed = false;
};
