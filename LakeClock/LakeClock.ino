// Waveshare ESP32-S3-Touch-LCD-1.28 (Rev 3). See README for dependencies.
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <SPI.h>
#include <Wire.h>
#include <Adafruit_GC9A01A.h>
#include <ArduinoJson.h>
#include <esp_http_client.h>
#include <esp_crt_bundle.h>
#include <time.h>

// Read decoded HTTP bodies in small chunks. ArduinoJson consumes this reader directly.
class HttpsReader {
  esp_http_client_handle_t client = nullptr;
  char buffer[768];
  int pos = 0, count = 0;
public:
  ~HttpsReader() { if (client) esp_http_client_cleanup(client); }
  int open(const String &url) {
    esp_http_client_config_t config{};
    config.url = url.c_str();
    config.timeout_ms = 10000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.user_agent = "LakeClock/0.1 (github.com/BradleyShirley/is-the-lake-full-today)";
    client = esp_http_client_init(&config);
    if (!client) return 0;
    esp_http_client_set_header(client, "Accept-Encoding", "identity");
    if (esp_http_client_open(client, 0) != ESP_OK || esp_http_client_fetch_headers(client) < 0) return 0;
    return esp_http_client_get_status_code(client);
  }
  int read() {
    if (pos >= count) {
      count = esp_http_client_read(client, buffer, sizeof(buffer));
      pos = 0;
      if (count <= 0) return -1;
    }
    return static_cast<unsigned char>(buffer[pos++]);
  }
  size_t readBytes(char *out, size_t length) {
    size_t i = 0;
    for (; i < length; ++i) {
      int c = read();
      if (c < 0) break;
      out[i] = c;
    }
    return i;
  }
  bool complete() const { return client && esp_http_client_is_complete_data_received(client); }
};

struct Lake {
  char date[11]{};
  float percent = 0, level = 0, weekChange = NAN;
};
struct Report {
  Lake lake;
  char city[48]{}, temperature[16]{}, rain[20]{}, wind[32]{};
  char status[32] = "Waiting for Wi-Fi";
};

// Only the worker owns its mutable report. The display gets complete snapshots.
QueueHandle_t reports;
const unsigned long minuteMs = 60000UL;
class Sources {
  Preferences cache;
  Report report;
  String forecastUrl, network;
  static bool due(uint32_t now, uint32_t deadline) { return int32_t(now - deadline) >= 0; }
  void publish() { xQueueOverwrite(reports, &report); }
  static int json(const String &url, JsonDocument &doc, JsonDocument &filter) {
    HttpsReader input;
    int status = input.open(url);
    if (status != 200) return status;
    return deserializeJson(doc, input, DeserializationOption::Filter(filter)) ? 0 : 200;
  }
  bool locate() {
    JsonDocument place, fields;
    for (const char *key : {"city", "latitude", "longitude"}) fields[key] = true;
    if (json("https://ipapi.co/json/", place, fields) != 200 ||
        !place["latitude"].is<double>() || !place["longitude"].is<double>() || !place["city"].is<const char*>()) return false;
    strlcpy(report.city, place["city"].as<const char*>(), sizeof(report.city));
    String point = "https://api.weather.gov/points/" + String(place["latitude"].as<double>(), 4) + "," + String(place["longitude"].as<double>(), 4);
    JsonDocument grid, select;
    select["properties"]["forecastHourly"] = true;
    int status = json(point, grid, select);
    if (status == 404) strlcpy(report.status, "Outside NWS coverage", sizeof(report.status));
    if (status != 200) return false;
    forecastUrl = grid["properties"]["forecastHourly"] | "";
    return forecastUrl.startsWith("https://api.weather.gov/");
  }
  bool weather() {
    if (forecastUrl.isEmpty() && !locate()) { forecastUrl = ""; return false; }
    JsonDocument data, filter;
    auto keys = filter["properties"]["periods"][0].to<JsonObject>();
    for (const char *key : {"temperature", "temperatureUnit", "windSpeed", "windDirection"}) keys[key] = true;
    keys["probabilityOfPrecipitation"]["value"] = true;
    int status = json(forecastUrl, data, filter);
    if (status == 404) forecastUrl = "";
    JsonObject hour = data["properties"]["periods"][0];
    if (status != 200 || !hour["temperature"].is<int>()) return false;
    snprintf(report.temperature, sizeof(report.temperature), "%d %s", hour["temperature"].as<int>(), hour["temperatureUnit"] | "");
    auto rain = hour["probabilityOfPrecipitation"]["value"];
    if (rain.is<int>()) snprintf(report.rain, sizeof(report.rain), "Rain %d%%", rain.as<int>());
    else strlcpy(report.rain, "Rain unavailable", sizeof(report.rain));
    snprintf(report.wind, sizeof(report.wind), "%s %s", hour["windSpeed"] | "Wind unavailable", hour["windDirection"] | "");
    return true;
  }
  // TWDB's daily records contain plain numeric fields. Locate columns by header.
  static int split(String line, String cells[], int maxCells) {
    int n = 0, from = 0;
    while (n < maxCells) {
      int comma = line.indexOf(',', from);
      cells[n] = comma < 0 ? line.substring(from) : line.substring(from, comma);
      cells[n].trim(); cells[n].replace("\"", "");
      ++n;
      if (comma < 0) break;
      from = comma + 1;
    }
    return n;
  }
  static bool number(const String &s, float &v) {
    char *end;
    v = strtof(s.c_str(), &end);
    return end != s.c_str() && *end == 0 && isfinite(v);
  }
  bool lake() {
    HttpsReader input;
    if (input.open("https://waterdatafortexas.org/reservoirs/individual/travis-30day.csv") != 200) return false;
    int dateCol = -1, percentCol = -1, levelCol = -1, used = 0, newest = 0;
    Lake rows[35];
    String line, cells[20];
    bool headers = false;
    int ch;
    do {
      ch = input.read();
      if (ch >= 0 && ch != '\n') {
        if (line.length() >= 1024) return false;
        line += char(ch); continue;
      }
      line.trim();
      if (line.length() && !line.startsWith("#")) {
        int count = split(line, cells, 20);
        if (!headers) {
          dateCol = percentCol = levelCol = -1;
          for (int i = 0; i < count; i++) {
            cells[i].toLowerCase(); cells[i].replace(" ", "_");
            if (cells[i] == "date") dateCol = i;
            if (cells[i] == "percent_full") percentCol = i;
            if (cells[i] == "water_level" || cells[i] == "mean_water_level") levelCol = i;
          }
          headers = dateCol >= 0 && levelCol >= 0 && percentCol >= 0;
        } else if (count > max(dateCol, max(levelCol, percentCol)) && used < 35) {
          Lake &row = rows[used];
          const String &date = cells[dateCol];
          if (date.length() == 10 && date[4] == '-' && date[7] == '-' && number(cells[percentCol], row.percent) && number(cells[levelCol], row.level) && row.percent >= 0 && row.percent <= 100) {
            date.toCharArray(row.date, sizeof(row.date));
            if (strcmp(row.date, rows[newest].date) > 0) newest = used;
            ++used;
          }
        }
      }
      line = "";
    } while (ch >= 0);
    if (!used || !input.complete()) return false;
    Lake result = rows[newest];
    if (strcmp(result.date, report.lake.date) < 0) return false;
    tm day{};
    if (!strptime(result.date, "%Y-%m-%d", &day)) return false;
    day.tm_hour = 12; day.tm_mday -= 7; day.tm_isdst = -1;
    mktime(&day);
    char weekAgo[11]; strftime(weekAgo, sizeof(weekAgo), "%Y-%m-%d", &day);
    for (int i = 0; i < used; i++) if (!strcmp(rows[i].date, weekAgo)) result.weekChange = result.level - rows[i].level;
    if (strcmp(result.date, report.lake.date) || result.percent != report.lake.percent || result.level != report.lake.level || !(result.weekChange == report.lake.weekChange || (isnan(result.weekChange) && isnan(report.lake.weekChange)))) {
      cache.putBytes("daily-v1", &result, sizeof(result));
    }
    report.lake = result;
    return true;
  }
public:
  void run() {
    cache.begin("lakeclock", false);
    if (cache.getBytesLength("daily-v1") == sizeof(Lake)) cache.getBytes("daily-v1", &report.lake, sizeof(Lake));
    publish();
    uint32_t nextLake = millis(), nextWeather = millis();
    bool online = false;
    for (;;) {
      uint32_t now = millis();
      if (WiFi.status() != WL_CONNECTED) {
        if (online) { strlcpy(report.status, "Offline", sizeof(report.status)); publish(); }
        online = false;
      } else if (time(nullptr) > 1700000000) {
        if (!online || network != WiFi.SSID()) {
          network = WiFi.SSID(); forecastUrl = ""; report.city[0] = report.temperature[0] = 0;
          nextWeather = now; online = true;
        }
        if (due(now, nextLake)) {
          bool ok = lake(); nextLake = millis() + (ok ? 360 : 5) * minuteMs; publish();
        }
        if (due(millis(), nextWeather)) {
          strlcpy(report.status, "Weather unavailable", sizeof(report.status));
          bool ok = weather();
          if (ok) report.status[0] = 0;
          else report.temperature[0] = 0;
          nextWeather = millis() + (ok ? 60 : 5) * minuteMs; publish();
        }
      }
      vTaskDelay(pdMS_TO_TICKS(300));
    }
  }
};

Adafruit_GC9A01A screen(9, 8, 14); // CS, DC, reset
GFXcanvas16 frame(240, 240);
WiFiManager wifi;
Sources sources;
Report view;
char portalName[24], portalKey[12];
volatile bool touchEvent = false;
void IRAM_ATTR touchInterrupt() { touchEvent = true; }

class Faces {
  enum Face { Clock, Weather, Travis, Setup };
  Face face = Clock;
  bool details = false, dirty = true, wasPortal = false;
  int batteryBars = -1;
  float batteryMv = 0;
  uint32_t lastBattery = 0, lastGesture = 0;
  time_t displayedMinute = -1;
  const uint16_t white = 0xffff, navy = 0x0864, blue = 0x032e, mint = 0x76f7;
  void label(String text, int y, int size = 2, uint16_t color = 0xffff) {
    // Keep labels within the usable chord of the circular screen.
    int dy = abs(y + size * 4 - 120);
    int width = 2 * sqrtf(max(0, 116 * 116 - dy * dy));
    int chars = max(1, width / (6 * size));
    if ((int)text.length() > chars) text = text.substring(0, chars - 1) + "~";
    frame.setTextSize(size); frame.setTextColor(color);
    frame.setCursor(120 - int(text.length()) * 3 * size, y); frame.print(text);
  }
  void battery() {
    frame.drawRoundRect(105, 18, 28, 12, 2, white); frame.fillRect(133, 21, 3, 6, white);
    if (batteryBars < 0) { label("?", 20, 1); return; }
    if (!batteryBars) { frame.fillRect(109, 21, 3, 6, 0xf800); return; }
    for (int i = 0; i < batteryBars; i++) frame.fillRect(108 + i * 6, 21, 4, 6, mint);
  }
  void sampleBattery() {
    uint32_t mv = analogReadMilliVolts(1) * 3; // Rev 3 divider: 200k over 100k.
    if (mv < 2500 || mv > 4400) { batteryBars = -1; batteryMv = 0; return; }
    batteryMv = batteryMv ? 0.8f * batteryMv + 0.2f * mv : mv;
    const int thresholds[] = {3500, 3700, 3850, 4020};
    if (batteryBars < 0) batteryBars = 0;
    while (batteryBars < 4 && batteryMv > thresholds[batteryBars] + 20) ++batteryBars;
    while (batteryBars > 0 && batteryMv < thresholds[batteryBars - 1] - 20) --batteryBars;
  }
  void gesture(bool portal) {
    if (!touchEvent) return;
    touchEvent = false;
    Wire.beginTransmission(0x15); Wire.write(0x01);
    if (Wire.endTransmission(false) || Wire.requestFrom(uint8_t(0x15), uint8_t(1)) != 1) return;
    int id = Wire.read();
    if (!id || millis() - lastGesture < 220) return;
    if (id == 3 || id == 4) {
      int count = portal ? 4 : 3;
      face = Face((int(face) + (id == 3 ? 1 : count - 1)) % count);
      details = false;
    }
    else if (id == 5 && face == Clock) { face = Travis; details = false; }
    else if (id == 5 && face == Travis) details = !details;
    else return;
    lastGesture = millis(); dirty = true;
  }
  void drawClock(time_t now) {
    label("CENTRAL TIME", 62, 2, mint);
    if (now < 1700000000) label("Syncing time", 103);
    else {
      tm local{}; localtime_r(&now, &local); char hour[12], date[28];
      strftime(hour, sizeof(hour), "%I:%M", &local); strftime(date, sizeof(date), "%a %b %d  %p", &local);
      label(hour[0] == '0' ? hour + 1 : hour, 88, 5); label(date, 143, 2);
    }
    label(view.lake.date[0] ? "Travis " + String(view.lake.percent, 1) + "%" : String("Lake report pending"), 180, 1);
  }
  void drawWeather() {
    label("LOCAL FORECAST", 54, 2, mint);
    label(view.city[0] ? view.city : "Locating device", 82);
    if (view.temperature[0]) {
      label(view.temperature, 108, 4); label(view.rain, 150); label(view.wind, 173, 1);
      if (view.status[0]) label(view.status, 188, 1);
    } else label(view.status[0] ? view.status : "Loading forecast", 125, 1);
  }
  void drawLake() {
    if (view.lake.date[0] && !details) {
      int top = 240 - lroundf(2.4f * constrain(view.lake.percent, 0.0f, 100.0f));
      if (top < 240) { frame.fillRect(0, top, 240, 240 - top, blue); frame.drawFastHLine(0, top, 240, mint); }
    }
    label("LAKE TRAVIS", 57, 2, mint);
    if (!view.lake.date[0]) { label("Awaiting lake data", 112, 2); return; }
    if (details) {
      label(String(view.lake.level, 2) + " ft", 95, 3);
      String trend = "7-day change unavailable";
      if (isfinite(view.lake.weekChange)) trend = String("7 days: ") + (view.lake.weekChange > 0 ? "+" : "") + String(view.lake.weekChange, 2) + " ft";
      label(trend, 139, 1);
    } else {
      label(String(view.lake.percent, 1) + "%", 95, 4);
      label(view.lake.percent >= 100 ? "At capacity" : "of capacity", 140, 2);
    }
    label(String("As of ") + view.lake.date, 174, 1);
  }
public:
  void tick() {
    if (xQueueReceive(reports, &view, 0) == pdTRUE) dirty = true;
    bool portal = wifi.getConfigPortalActive();
    if (portal != wasPortal) { face = portal ? Setup : Clock; details = false; dirty = true; }
    gesture(portal);
    if (!lastBattery || millis() - lastBattery >= 3000) {
      int previous = batteryBars; sampleBattery(); lastBattery = millis(); dirty |= previous != batteryBars;
    }
    time_t now = time(nullptr);
    if (!dirty && portal == wasPortal && now / 60 == displayedMinute) return;
    wasPortal = portal; displayedMinute = now / 60; dirty = false;
    if (!frame.getBuffer()) return;
    frame.fillScreen(navy); frame.setTextWrap(false);
    if (face == Setup) {
      label("WI-FI SETUP", 54, 2, mint); label("Join this network", 85, 1); label(portalName, 101, 2);
      label(String("Key: ") + portalKey, 134, 1); label("Open 192.168.4.1", 158, 1); label("Swipe for clock or lake", 180, 1);
    } else if (face == Clock) drawClock(now);
    else if (face == Weather) drawWeather();
    else drawLake();
    battery(); screen.drawRGBBitmap(0, 0, frame.getBuffer(), 240, 240);
  }
};
Faces faces;

void setup() {
  Serial.begin(115200);
  SPI.begin(10, 12, 11, 9); screen.begin();
  pinMode(2, OUTPUT); digitalWrite(2, HIGH); screen.fillScreen(0x0864);
  screen.setCursor(66, 115); screen.print("Starting LakeClock");
  Wire.begin(6, 7); pinMode(13, OUTPUT); digitalWrite(13, LOW); delay(10); digitalWrite(13, HIGH); delay(100);
  pinMode(5, INPUT_PULLUP); attachInterrupt(digitalPinToInterrupt(5), touchInterrupt, FALLING);
  reports = xQueueCreate(1, sizeof(Report));
  if (!reports || !frame.getBuffer()) { screen.fillScreen(0); screen.setCursor(54, 118); screen.print("Display memory error"); while (true) delay(1000); }
  WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true);
  snprintf(portalName, sizeof(portalName), "LakeClock-%04X", unsigned(ESP.getEfuseMac() & 0xffff));
  snprintf(portalKey, sizeof(portalKey), "%08lX", (unsigned long)esp_random());
  wifi.setConfigPortalBlocking(false); wifi.setConnectTimeout(10);
  wifi.autoConnect(portalName, portalKey);
  configTzTime("CST6CDT,M3.2.0/2,M11.1.0/2", "pool.ntp.org", "time.nist.gov");
  if (xTaskCreate([](void *) { sources.run(); }, "feeds", 16384, nullptr, 1, nullptr) != pdPASS) strlcpy(view.status, "Network task unavailable", sizeof(view.status));
}

void loop() {
  wifi.process(); faces.tick(); delay(8);
}
