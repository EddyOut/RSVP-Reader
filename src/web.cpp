// Wi-Fi upload mode: joins the saved network or opens the "RSVP-Reader" hotspot,
// then serves the upload page (web/index.html, embedded gzipped at build time).
#include <WiFi.h>
#include <esp_wifi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include "app.h"
#include "web_index.h"

static WebServer* srv = nullptr;
static bool apMode = true;
static String ipStr;
static uint32_t evCount = 0;
static String lastEv;

static File upFile;
static String upTmp, upFinal, upErr, upKind, upId;
static const size_t UPBUF = 16384;
static uint8_t* upBuf = nullptr;
static size_t upBufN = 0;


static volatile uint32_t staJoins = 0, staLeaves = 0, probeReqs = 0;
static volatile int lastLeaveReason = -1;
static uint32_t apStartedAt = 0;

static void onWifiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED: staJoins++; break;
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
      staLeaves++;
      lastLeaveReason = 0;
      break;
    default: break;
  }
}

uint32_t webStaJoins() { return staJoins; }
uint32_t webStaLeaves() { return staLeaves; }
uint32_t webProbeReqs() { return probeReqs; }
int webLastLeaveReason() { return lastLeaveReason; }
uint32_t webApAgeSec() { return apStartedAt ? (millis() - apStartedAt) / 1000 : 0; }
int webStaCount() { return apMode ? WiFi.softAPgetStationNum() : 0; }

String webIP() { return ipStr; }
bool webIsAP() { return apMode; }
uint32_t webEventCount() { return evCount; }
String webLastEvent() { return lastEv; }

static bool validId(const String& s) {
  if (s.length() < 4 || s.length() > 16) return false;
  for (size_t i = 0; i < s.length(); i++) if (!isxdigit((uint8_t)s[i])) return false;
  return true;
}

static bool flushBuf() {
  if (upBufN == 0) return true;
  size_t w = upFile.write(upBuf, upBufN);
  bool ok = (w == upBufN);
  upBufN = 0;
  return ok;
}

static size_t fileSize(const String& p) {
  File f = LittleFS.open(p, "r");
  if (!f) return 0;
  size_t s = f.size();
  f.close();
  return s;
}

static void handleUpload() {
  HTTPUpload& u = srv->upload();
  if (u.status == UPLOAD_FILE_START) {
    upErr = "";
    upBufN = 0;
    upId = srv->arg("id");
    upKind = srv->arg("kind");
    if (!validId(upId) || (upKind != "txt" && upKind != "json")) { upErr = "Bad id or kind"; return; }
    size_t sz = (size_t)srv->arg("size").toInt();
    if (upKind == "txt" && sz > MAX_BOOK_BYTES) { upErr = "Book too large (max 3 MB of text)"; return; }
    upFinal = "/b/" + upId + "." + upKind;
    upTmp = upFinal + ".tmp";
    size_t freeB = LittleFS.totalBytes() - LittleFS.usedBytes() + fileSize(upFinal);
    if (sz + 65536 > freeB) { upErr = "Not enough space on the reader. Delete a book first."; return; }
    if (!upBuf) upBuf = (uint8_t*)malloc(UPBUF);
    if (!upBuf) { upErr = "Out of memory"; return; }
    upFile = LittleFS.open(upTmp, "w");
    if (!upFile) { upErr = "Cannot create file"; return; }
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (upErr.length() || !upFile) return;
    size_t n = u.currentSize;
    const uint8_t* d = u.buf;
    while (n) {
      size_t c = min(n, UPBUF - upBufN);
      memcpy(upBuf + upBufN, d, c);
      upBufN += c;
      d += c;
      n -= c;
      if (upBufN == UPBUF && !flushBuf()) { upErr = "Write failed (storage full?)"; break; }
    }
  } else if (u.status == UPLOAD_FILE_END) {
    if (upFile) {
      if (!upErr.length() && !flushBuf()) upErr = "Write failed (storage full?)";
      upFile.close();
    }
    if (upErr.length()) { LittleFS.remove(upTmp); return; }
    LittleFS.remove(upFinal);
    if (!LittleFS.rename(upTmp, upFinal)) upErr = "Rename failed";
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    if (upFile) upFile.close();
    LittleFS.remove(upTmp);
    upErr = "Upload aborted";
  }
}

static void handleUploadDone() {
  if (upErr.length()) { srv->send(500, "text/plain", upErr); return; }
  if (upKind == "json") {
    String title = upId;
    for (auto& b : listBooks()) if (b.id == upId) title = b.title;
    lastEv = "Received: " + title;
    evCount++;
  }
  srv->send(200, "application/json", "{\"ok\":true}");
}

static void handleRoot() {
  srv->sendHeader("Content-Encoding", "gzip");
  srv->sendHeader("Cache-Control", "no-cache");
  srv->send_P(200, "text/html", (const char*)WEB_INDEX_GZ, WEB_INDEX_GZ_LEN);
}

static void handleInfo() {
  JsonDocument doc;
  doc["total"] = LittleFS.totalBytes();
  doc["used"] = LittleFS.usedBytes();
  doc["mode"] = apMode ? "ap" : "sta";
  doc["ssid"] = apMode ? String(AP_SSID) : WiFi.SSID();
  doc["savedSsid"] = settings.wifiSsid;
  doc["ip"] = ipStr;
  doc["maxBook"] = MAX_BOOK_BYTES;
  doc["version"] = FW_VERSION;
  String out;
  serializeJson(doc, out);
  srv->send(200, "application/json", out);
}

static void handleBooks() {
  JsonDocument doc;
  JsonArray a = doc.to<JsonArray>();
  for (auto& b : listBooks()) {
    JsonObject o = a.add<JsonObject>();
    o["id"] = b.id;
    o["title"] = b.title;
    o["author"] = b.author;
    o["words"] = b.words;
    o["pos"] = b.pos;
    o["bytes"] = b.bytes;
  }
  String out;
  serializeJson(doc, out);
  srv->send(200, "application/json", out);
}

static void handleDelete() {
  String id = srv->arg("id");
  if (!validId(id)) { srv->send(400, "text/plain", "Bad id"); return; }
  if (!deleteBook(id)) { srv->send(404, "text/plain", "Not found"); return; }
  lastEv = "Deleted a book";
  evCount++;
  srv->send(200, "application/json", "{\"ok\":true}");
}

static void handleWifi() {
  settings.wifiSsid = srv->arg("ssid");
  settings.wifiPass = srv->arg("pass");
  settings.wifiSsid.trim();
  saveSettings();
  lastEv = settings.wifiSsid.length() ? "Saved Wi-Fi: " + settings.wifiSsid : "Forgot saved Wi-Fi";
  evCount++;
  srv->send(200, "text/plain", settings.wifiSsid.length() ? "Saved. The reader will join this network next time you start Wi-Fi upload." : "Saved Wi-Fi forgotten.");
}

bool webStart() {
  WiFi.persistent(false);
  static bool eventsHooked = false;
  if (!eventsHooked) { WiFi.onEvent(onWifiEvent); eventsHooked = true; }
  staJoins = staLeaves = probeReqs = 0;
  lastLeaveReason = -1;
  apMode = true;
  if (settings.wifiSsid.length()) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str());
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONNECT_MS) delay(100);
    if (WiFi.status() == WL_CONNECTED) {
      apMode = false;
      ipStr = WiFi.localIP().toString();
    }
  }
  if (apMode) {
    // ESP32-S3: an abrupt mode switch, or starting the AP right after a STA
    // disconnect, can leave the hotspot visible but unable to accept clients.
    // Use clean transitions with delays, and channel 6.
    WiFi.mode(WIFI_OFF);
    delay(500);
    WiFi.mode(WIFI_AP);
    delay(500);
    IPAddress apIP(192, 168, 4, 1);
    WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
    bool ok = WiFi.softAP(AP_SSID, nullptr, 6, 0, 4);
    delay(300);
    ipStr = WiFi.softAPIP().toString();
    if (!ok) ipStr += " (hotspot failed)";
    apStartedAt = millis();
    WiFi.setSleep(false);
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);
  }
  MDNS.begin(MDNS_NAME);
  MDNS.addService("http", "tcp", 80);
  srv = new WebServer(80);
  srv->on("/", HTTP_GET, handleRoot);
  srv->on("/api/info", HTTP_GET, handleInfo);
  srv->on("/api/books", HTTP_GET, handleBooks);
  srv->on("/api/delete", HTTP_POST, handleDelete);
  srv->on("/api/wifi", HTTP_POST, handleWifi);
  srv->on("/api/upload", HTTP_POST, handleUploadDone, handleUpload);
  srv->onNotFound([]() { srv->send(404, "text/plain", "Not found"); });
  srv->begin();
  lastEv = "";
  return !apMode;
}

void webLoop() {
  if (srv) srv->handleClient();
}

void webStop() {
  if (srv) {
    srv->stop();
    delete srv;
    srv = nullptr;
  }
  if (upBuf) { free(upBuf); upBuf = nullptr; }
  MDNS.end();
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}
