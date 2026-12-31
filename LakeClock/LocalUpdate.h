#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_ota_ops.h>

// The physical BOOT button opens a temporary update page on the local network.
class LocalUpdate {
  WebServer web{8080};
  esp_ota_handle_t handle = 0;
  const esp_partition_t *slot = nullptr;
  bool enabled = false, holding = false, consumed = false, ready = false;
  uint32_t pressedAt = 0, openedAt = 0, rebootAt = 0;
  String authority, origin;
  char key[13]{};

  void discard() {
    if (handle) esp_ota_abort(handle);
    handle = 0;
    ready = false;
  }
  bool allowed() {
    return web.hostHeader() == authority && web.authenticate("clock", key);
  }
  bool postAllowed() {
    return enabled && millis() - openedAt < 300000 && web.header("Origin") == origin && allowed();
  }
  void receive() {
    HTTPUpload &file = web.upload();
    switch (file.status) {
      case UPLOAD_FILE_START:
        discard();
        if (!postAllowed() || file.name != "firmware" ||
            !file.filename.endsWith(".ino.bin")) return;
        slot = esp_ota_get_next_update_partition(nullptr);
        if (slot && esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) handle = 0;
        break;
      case UPLOAD_FILE_WRITE:
        if (handle && (millis() - openedAt >= 300000 ||
            esp_ota_write(handle, file.buf, file.currentSize) != ESP_OK)) discard();
        break;
      case UPLOAD_FILE_END:
        if (handle) { ready = esp_ota_end(handle) == ESP_OK; handle = 0; }
        break;
      case UPLOAD_FILE_ABORTED: discard(); break;
    }
  }
public:
  bool active() const { return enabled; }
  String address() const { return authority; }
  const char *password() const { return key; }
  void begin() {
    pinMode(0, INPUT_PULLUP);
    const char *headers[] = {"Origin"};
    web.collectHeaders(headers, 1);
    web.on("/", HTTP_GET, [this]() {
      if (!allowed()) { web.requestAuthentication(DIGEST_AUTH, "LakeClock"); return; }
      web.sendHeader("Cache-Control", "no-store");
      web.send(200, "text/html",
        "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>LakeClock update</title><h1>Update LakeClock</h1>"
        "<p>Select LakeClock.ino.bin from the firmware build and keep the clock powered.</p>"
        "<form method=post action=/install enctype=multipart/form-data>"
        "<input required type=file name=firmware accept=.bin><button>Install and restart</button></form>");
    });
    web.on("/install", HTTP_POST, [this]() {
      if (!postAllowed()) { discard(); web.send(403, "text/plain", "Update access denied."); return; }
      if (!ready || !slot || esp_ota_set_boot_partition(slot) != ESP_OK) {
        discard(); web.send(400, "text/plain", "Update rejected. Choose the LakeClock application binary."); return;
      }
      ready = false;
      web.send(200, "text/plain", "Firmware installed. LakeClock is restarting.");
      rebootAt = millis() + 700;
    }, [this]() { receive(); });
  }
  void tick() {
    uint32_t now = millis();
    if (rebootAt) { if (int32_t(now - rebootAt) >= 0) ESP.restart(); return; }
    if (enabled) {
      if (now - openedAt >= 300000 || WiFi.status() != WL_CONNECTED) {
        discard(); web.stop(); enabled = false;
      } else web.handleClient();
    }
    if (digitalRead(0) == HIGH) { holding = consumed = false; return; }
    if (!holding) { holding = true; pressedAt = now; }
    if (consumed || now - pressedAt < 3000) return;
    consumed = true;
    if (enabled || WiFi.status() != WL_CONNECTED) return;
    authority = WiFi.localIP().toString() + ":8080";
    origin = "http://" + authority;
    snprintf(key, sizeof(key), "%08lX%04X", (unsigned long)esp_random(), unsigned(esp_random() & 0xffff));
    openedAt = now; enabled = true; web.begin();
  }
};
