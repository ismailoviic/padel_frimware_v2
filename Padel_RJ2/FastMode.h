#pragma once
#include <Preferences.h>

// Fast reporting is on trial. If it does not hold up, the board goes back to the
// build 4 behaviour (3 s reports, blinking white LEDs) and stays there until a
// newer build is installed. It starts after the OTA check, which it never touches.
namespace fastmode {
constexpr uint32_t REPORT_MS = 200;
constexpr uint32_t STABLE_MS = 300000;  // the trial lasts 5 minutes
constexpr uint32_t SILENT_MS = 120000;  // longest wait for a send during it
constexpr uint32_t MIN_SENDS = 600;     // at least 2 a second on average
constexpr int MAX_TRIES = 3;            // boots allowed without finishing it

Preferences store;
volatile bool on = false;  // also read by the sensor task
bool proven = false;
uint32_t began = 0, lastSend = 0, sends = 0;

void off(const char *why) {
  on = false;
  store.putBool("off", true);
  Serial.printf("Fast mode off: %s. Back to 3 s reports.\n", why);
}

void begin(int build, bool allowed) {
  on = false;
  if (!store.begin("rj2fast", false)) return;
  if (store.getInt("build", 0) != build) {  // a new build gets a new trial
    store.clear();
    store.putInt("build", build);
  }
  if (!allowed || store.getBool("off", false)) return;
  const int tries = store.getInt("tries", 0) + 1;
  if (tries > MAX_TRIES) { off("restarted too often"); return; }
  if (!store.putInt("tries", tries)) return;  // cannot count, so do not try
  began = lastSend = millis();
  sends = 0;
  proven = false;
  on = true;
}

void sent() {
  lastSend = millis();
  sends++;
}

void check() {
  if (!on || proven) return;
  const uint32_t now = millis();
  if (now - lastSend >= SILENT_MS) off("nothing sent for 2 minutes");
  else if (now - began >= STABLE_MS) {
    if (sends < MIN_SENDS) { off("connection too slow"); return; }
    proven = true;
    store.putInt("tries", 0);
    Serial.println("Fast mode confirmed.");
  }
}
}  // namespace fastmode
