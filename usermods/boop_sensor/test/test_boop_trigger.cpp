// c++ -std=c++11 -Wall -I.. test_boop_trigger.cpp -o /tmp/t && /tmp/t
#include "boop_trigger.h"
#include <cstdio>
#include <map>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// Run from t0 to t1 in 5 ms steps; edges maps a time to the number of edges seen there.
static int run(BoopTrigger& b, uint32_t t0, uint32_t t1, std::map<uint32_t, uint32_t> edges) {
  int n = 0;
  for (uint32_t t = t0; t != t1; t += 5) n += b.update(t, edges.count(t) ? edges[t] : 0);
  return n;
}
static BoopTrigger ready(uint32_t at = 0) { BoopTrigger b; b.begin(at); run(b, at, at + 2000, {}); return b; }

int main() {
  { auto b = ready(); CHECK(b.armed()); CHECK(run(b, 2000, 9000, {{3000, 6}}) == 1); }            // one sharp burst
  { auto b = ready(); CHECK(run(b, 2000, 9000, {{3000, 3}}) == 1); }                              // weakest real hit
  { auto b = ready(); CHECK(run(b, 2000, 9000, {{3000, 2}}) == 0); }                              // single glitch
  { auto b = ready(); CHECK(run(b, 2000, 9000, {{3000, 2}, {3400, 2}, {3800, 2}}) == 0); }        // glitches far apart
  { auto b = ready(); CHECK(run(b, 2000, 9000, {{3000, 1}, {3050, 1}, {3100, 1}}) == 1); }        // slow burst adds up
  { auto b = ready(); CHECK(run(b, 2000, 9000, {{3000, 40}, {3500, 9}, {4000, 9}, {4170, 5}}) == 1); }  // 1.17 s ringing
  { auto b = ready(); CHECK(run(b, 2000, 9000, {{3000, 6}, {5000, 6}, {7000, 6}}) == 3); }        // three boops, 2 s apart
  {  // still rattling when the lockout ends: no second boop until it has been still
    auto b = ready(); std::map<uint32_t, uint32_t> e;
    for (uint32_t t = 3000; t < 8000; t += 100) e[t] = 4;
    e[9000] = 5;
    CHECK(run(b, 2000, 12000, e) == 2);
  }
  { BoopTrigger b; b.begin(0); CHECK(run(b, 0, 1400, {{100, 9}, {700, 9}}) == 0); }               // handling at boot
  { auto b = ready(0xFFFFFFFFu - 4004u); CHECK(run(b, 0xFFFFFFFFu - 2004u, 6000, {{0xFFFFFFFFu - 4u, 6}, {3000, 6}}) == 2); }  // millis() rollover
  printf(fails ? "%d checks failed\n" : "all checks passed\n", fails);
  return fails != 0;
}
