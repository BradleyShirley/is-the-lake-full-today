#pragma once
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Preferences.h>

class LakeScenes {
  enum Scene { Quiet, Bass, CatchCard, Monster, Boat };
  Scene scene = Quiet;
  Preferences saves;
  String lastFull;
  uint32_t started = 0, nextFish = 0, lastTitle = 0;
  unsigned taps = 0, ounces = 0, best = 0;
  bool inLake = false;
  int fishX = 0, fishY = 0;

  void start(Scene which, uint32_t now) {
    scene = which;
    started = now;
    nextFish = now + 15000 + esp_random() % 80000;
  }
  static void caption(GFXcanvas16 &g, const String &s, int y) {
    g.setTextSize(1);
    g.setTextColor(0xffff);
    g.setCursor(120 - 3 * int(s.length()), y);
    g.print(s);
  }
  static String weight(unsigned oz) {
    return String(oz / 16) + " lb " + String(oz % 16) + " oz";
  }
public:
  void begin() {
    saves.begin("lake-scenes", false);
    best = saves.getUInt("best-oz", 0);
    lastFull = saves.getString("full-date", "");
  }
  void leave() {
    inLake = false;
    taps = 0;
    scene = Quiet;
  }
  bool tap(int x, int y, uint32_t now) {
    if (scene == Bass && now - started < 1800 && abs(x - fishX) <= 17 && abs(y - fishY) <= 14) {
      ounces = 12 + esp_random() % 117;
      if (ounces > best) { best = ounces; saves.putUInt("best-oz", best); }
      start(CatchCard, now);
      return true;
    }
    if (x >= 50 && x <= 190 && y >= 38 && y <= 60) {
      if (now - lastTitle > 1000) taps = 0;
      lastTitle = now;
      if (++taps == 5) { start(Monster, now); taps = 0; }
      return true;
    }
    taps = 0;
    return false;
  }
  bool caught() const { return scene == CatchCard; }
  void card(GFXcanvas16 &g) {
    caption(g, "GONE FISHING", 151);
    caption(g, "Largemouth bass  " + weight(ounces), 164);
    caption(g, "Personal best  " + weight(best), 177);
  }
  void draw(GFXcanvas16 &g, uint32_t now, float percent, const char *crossing, time_t clock) {
    if (!inLake) { inLake = true; start(Quiet, now); }
    if (crossing[0] && lastFull != crossing) {
      lastFull = crossing;
      saves.putString("full-date", crossing);
      start(Boat, now);
    }
    if (scene == Quiet && int32_t(now - nextFish) >= 0 && percent > 0) start(Bass, now);
    uint32_t elapsed = now - started;
    int surface = 99 - lroundf(constrain(percent, 0.0f, 100.0f) * 0.28f);
    if (scene == Bass) {
      if (elapsed < 1800) {
        float t = elapsed / 1800.0f;
        fishX = 78 + lroundf(83 * t);
        fishY = surface - lroundf(4 * t * (1 - t) * 14);
        g.fillTriangle(fishX - 5, fishY, fishX - 12, fishY - 4, fishX - 12, fishY + 4, 0x66eb);
        g.fillRoundRect(fishX - 6, fishY - 3, 15, 7, 3, 0xaf30);
        g.drawPixel(fishX + 6, fishY - 1, 0x0000);
      } else if (elapsed < 2700) {
        for (int r : {1, 6}) {
          int span = r + (elapsed - 1800) / 110;
          g.drawFastHLine(161 - span, surface + r / 3, 2 * span, 0x9ffb);
        }
      } else start(Quiet, now);
    } else if (scene == Monster) {
      if (elapsed >= 5000) { start(Quiet, now); return; }
      float rise = sinf(PI * elapsed / 5000.0f);
      int x = 76 + elapsed / 100;
      for (int i = 0; i < 3; i++)
        g.fillRoundRect(x + 12 * i, surface - int(5 * rise), 9, 2 + int(5 * rise), 3, 0x562e);
      for (int i : {0, 5}) g.fillCircle(x + 39 + i, surface - int(7 * rise), 1, 0xff49);
    } else if (scene == Boat) {
      if (elapsed >= 6500) { start(Quiet, now); return; }
      int x = 60 + elapsed / 95;
      g.fillTriangle(x, surface - 3, x + 24, surface - 3, x + 15, surface + 3, 0xfe29);
      g.drawFastVLine(x + 9, surface - 14, 11, 0xffff);
      g.fillRect(x + 9, surface - 16, 56, 10, 0xfbe0);
      g.setTextSize(1); g.setTextColor(0x0821); g.setCursor(x + 10, surface - 15); g.print("FULL POOL");
    } else if (scene == CatchCard && elapsed >= 5500) start(Quiet, now);

    tm local{};
    if (clock < 1700000000 || !localtime_r(&clock, &local) || local.tm_hour >= 5) return;
    g.fillTriangle(58, 103, 68, 89, 78, 103, 0xec86);
    g.fillTriangle(65, 103, 69, 96, 73, 103, 0x20a2);
    g.fillTriangle(80, 103, 83, 96 + int((now / 220) % 3), 86, 103, 0xfd20);
    uint32_t star = now % 23000;
    if (star < 850) {
      int x = 85 + star / 16, y = 62 + star / 160;
      g.drawLine(x - 6, y - 2, x, y, 0x9eff); g.drawPixel(x, y, 0xffff);
    }
  }
};
