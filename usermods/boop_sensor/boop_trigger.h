// Decides when a burst of edges from a spring shock switch counts as one boop.
// Plain C++ without Arduino calls, so test/test_boop_trigger.cpp can check it on a computer.
#pragma once
#include <stdint.h>

// Measured on a Newsheen puck (Dec 2026, SW-18020P and an unmarked clear one, lying flat):
//  - a single contact can be as short as 0.01 ms, so edges are counted in an interrupt
//  - every real hit had at least 2 contacts, which is 3 edges or more
//  - the spring can settle on the other side (closed instead of open), so only changes matter, not the level
//  - the longest ringing was 1.17 s
class BoopTrigger {
 public:
  uint16_t minEdges = 3;      // edges needed within WINDOW_MS
  uint32_t lockoutMs = 1500;  // after a boop, ignore the sensor this long...
  static constexpr uint32_t QUIET_MS = 250;   // ...and until it has been still for this long
  static constexpr uint32_t WINDOW_MS = 150;

  // After boot, or when the settings change: treat the sensor as ringing so handling does not count.
  void begin(uint32_t now) { armed_ = false; since_ = lastEdge_ = now; count_ = 0; }

  // newEdges = edges seen since the last call. Returns true once per boop.
  bool update(uint32_t now, uint32_t newEdges) {
    if (newEdges) lastEdge_ = now;
    if (!armed_) {
      if (now - since_ >= lockoutMs && now - lastEdge_ >= QUIET_MS) { armed_ = true; count_ = 0; }
      return false;
    }
    if (!newEdges) {
      if (count_ && now - since_ > WINDOW_MS) count_ = 0;  // a lone glitch: forget it
      return false;
    }
    if (count_ == 0 || now - since_ > WINDOW_MS) { count_ = 0; since_ = now; }
    count_ += newEdges;
    if (count_ < minEdges) return false;
    armed_ = false;
    since_ = now;
    count_ = 0;
    return true;
  }
  bool armed() const { return armed_; }

 private:
  bool armed_ = false;
  uint32_t since_ = 0;     // start of the lockout, or of the current window when armed
  uint32_t lastEdge_ = 0;
  uint32_t count_ = 0;
};
