// Wi-Fi upload mode: joins the saved network or opens the "RSVP-Reader" hotspot,
// then serves the upload page (web/index.html, embedded gzipped at build time).
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_random.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include "app.h"
#include "appass.h"
#include "web_index.h"

static WebServer* srv = nullptr;
static bool apMode = true;
static String ipStr;
static uint32_t evCount = 0;
static String lastEv;

// A book arrives as two uploads: the text, then its index (title, chapters).
// The text is parked as /b/<id>.txt.new and nothing replaces the book already
// on the reader until the index has arrived too. A failed or abandoned upload
// therefore leaves the old copy untouched.
static File upFile;
static String upTmp, upErr, upKind, upId;
static const size_t UPBUF = 16384;
static uint8_t* upBuf = nullptr;
static size_t upBufN = 0, upTotal = 0, upLimit = 0;
static bool upSeen = false;  // this request carried a file part
static bool joinFailed = false;
static uint32_t lastReq = 0;  // when the page last asked for anything
static const char REFUSED[] = "Refused. Open this page at the address shown on the reader's screen.";

static String stagedTxt(const String& id) { return "/b/" + id + ".txt.new"; }

int webStaCount() { return apMode ? WiFi.softAPgetStationNum() : 0; }

uint32_t webIdleMs() { return millis() - lastReq; }
String webIP() { return ipStr; }
bool webIsAP() { return apMode; }
bool webJoinFailed() { return joinFailed; }
uint32_t webEventCount() { return evCount; }
String webLastEvent() { return lastEv; }

static bool validId(const String& s) {
  if (s.length() < 4 || s.length() > 16) return false;
  for (size_t i = 0; i < s.length(); i++) if (!isxdigit((uint8_t)s[i])) return false;
  return true;
}

// The API answers only when it is addressed by the reader's own address or
// name. A request that arrives under any other name got here through DNS that
// somebody else controls (DNS rebinding), whatever its Origin says.
static bool ownHost() {
  String h = srv->hostHeader();
  h.toLowerCase();
  if (h.endsWith(":80")) h.remove(h.length() - 3);
  return h == (apMode ? WiFi.softAPIP() : WiFi.localIP()).toString() || h == MDNS_NAME ".local";
}

// Refuse state-changing requests that a page on another site told the browser
// to send. Browsers attach Origin to cross-site POSTs; it must name this host.
static bool sameOrigin() {
  if (!ownHost()) return false;
  String origin = srv->header("Origin");
  if (!origin.length()) return true;  // not a browser cross-site request
  int i = origin.indexOf("://");
  return i >= 0 && origin.substring(i + 3).equalsIgnoreCase(srv->hostHeader());
}

static bool flushBuf() {
  if (upBufN == 0) return true;
  size_t w = upFile.write(upBuf, upBufN);
  bool ok = (w == upBufN);
  upBufN = 0;
  return ok;
}

static void handleUpload() {
  HTTPUpload& u = srv->upload();
  lastReq = millis();
  if (u.status == UPLOAD_FILE_START) {
    if (upFile) upFile.close();
    upSeen = true;
    upErr = "";
    upTmp = "";
    upBufN = 0;
    upTotal = 0;
    upId = srv->arg("id");
    upKind = srv->arg("kind");
    if (!sameOrigin()) { upErr = REFUSED; return; }
    if (!validId(upId) || (upKind != "txt" && upKind != "json")) { upErr = "Bad id or kind"; return; }
    upLimit = upKind == "txt" ? MAX_BOOK_BYTES : MAX_META_BYTES;
    long claim = srv->arg("size").toInt();
    if (claim <= 0) { upErr = "Missing size"; return; }
    size_t sz = (size_t)claim;
    if (sz > upLimit) { upErr = upKind == "txt" ? "Book too large (max 3 MB of text)" : "Chapter list too large"; return; }
    upLimit = sz;  // room is reserved for what the request says it carries, so hold it to that
    if (upKind == "json" && !LittleFS.exists(stagedTxt(upId))) { upErr = "The book text did not arrive first. Please try again."; return; }
    if (upKind == "txt") LittleFS.remove(stagedTxt(upId));  // text left by an earlier attempt that never got its index
    upTmp = "/b/" + upId + "." + upKind + ".tmp";
    // The copy already on the reader stays until the new one is complete, so
    // the new one needs room of its own.
    // The text leaves headroom for its index and for saving reading positions.
    size_t freeB = LittleFS.totalBytes() - LittleFS.usedBytes();
    if (sz + (upKind == "txt" ? 65536 : 8192) > freeB) { upErr = "Not enough space on the reader. Delete a book first."; return; }
    if (!upBuf) upBuf = (uint8_t*)malloc(UPBUF);
    if (!upBuf) { upErr = "Out of memory"; return; }
    upFile = LittleFS.open(upTmp, "w");
    if (!upFile) { upErr = "Cannot create file"; return; }
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (upErr.length() || !upFile) return;
    size_t n = u.currentSize;
    const uint8_t* d = u.buf;
    upTotal += n;
    if (upTotal > upLimit) { upErr = "Upload is larger than it said it would be"; return; }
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
    if (!upErr.length() && upTotal == 0) upErr = "Empty upload";
    if (!upErr.length() && !storageWrote(upTmp, upTotal)) upErr = "Write failed (storage full?)";
    if (upErr.length()) {
      if (upTmp.length()) LittleFS.remove(upTmp);
      return;
    }
    if (upKind == "txt") {
      if (!storageReplace(upTmp, stagedTxt(upId))) upErr = "Rename failed";
      return;
    }
    // Index arrived: put both halves in place, text first. A power cut
    // between the two renames leaves a new book as text only (removed by the
    // sweep at the next start) or a replaced book with its old chapter list
    // (uploading it again puts that right).
    if (!storageReplace(stagedTxt(upId), "/b/" + upId + ".txt") || !storageReplace(upTmp, "/b/" + upId + ".json")) upErr = "Rename failed";
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    if (upFile) upFile.close();
    if (upTmp.length()) LittleFS.remove(upTmp);
    upErr = "Upload aborted";
  }
}

static void handleUploadDone() {
  if (!upSeen) { srv->send(400, "text/plain", "No file in the request"); return; }
  upSeen = false;
  if (upErr.length()) { srv->send(upErr == REFUSED ? 403 : 500, "text/plain", upErr); return; }
  if (upKind == "json") {
    String title = upId;
    for (auto& b : listBooks()) if (b.id == upId) title = b.title;
    lastEv = "Received: " + title;
    evCount++;
  }
  srv->send(200, "application/json", "{\"ok\":true}");
}

static void handleRoot() {
  lastReq = millis();
  srv->sendHeader("Content-Encoding", "gzip");
  srv->sendHeader("Cache-Control", "no-cache");
  srv->send_P(200, "text/html", (const char*)WEB_INDEX_GZ, WEB_INDEX_GZ_LEN);
}

static void handleInfo() {
  lastReq = millis();
  if (!ownHost()) { srv->send(403, "text/plain", REFUSED); return; }
  JsonDocument doc;
  doc["total"] = LittleFS.totalBytes();
  doc["used"] = LittleFS.usedBytes();
  doc["mode"] = apMode ? "ap" : "sta";
  doc["ssid"] = apMode ? String(AP_SSID) : WiFi.SSID();
  doc["savedSsid"] = settings.wifiSsid;
  doc["ip"] = ipStr;
  doc["maxBook"] = MAX_BOOK_BYTES;
  doc["version"] = fwVersionFull();
  String out;
  serializeJson(doc, out);
  srv->send(200, "application/json", out);
}

static void handleBooks() {
  lastReq = millis();
  if (!ownHost()) { srv->send(403, "text/plain", REFUSED); return; }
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
  lastReq = millis();
  if (!sameOrigin()) { srv->send(403, "text/plain", REFUSED); return; }
  String id = srv->arg("id");
  if (!validId(id)) { srv->send(400, "text/plain", "Bad id"); return; }
  if (!deleteBook(id)) { srv->send(404, "text/plain", "Not found"); return; }
  lastEv = "Deleted a book";
  evCount++;
  srv->send(200, "application/json", "{\"ok\":true}");
}

static void handleWifi() {
  lastReq = millis();
  if (!sameOrigin()) { srv->send(403, "text/plain", REFUSED); return; }
  String ssid = srv->arg("ssid"), pass = srv->arg("pass");
  ssid.trim();
  if (ssid.length() > 32) { srv->send(400, "text/plain", "Network name is too long (32 characters at most)."); return; }
  if (ssid.length() && pass.length() && (pass.length() < 8 || pass.length() > 63)) { srv->send(400, "text/plain", "A Wi-Fi password is 8 to 63 characters."); return; }
  settings.wifiSsid = ssid;
  settings.wifiPass = ssid.length() ? pass : String();
  saveSettings();
  lastEv = settings.wifiSsid.length() ? "Saved Wi-Fi: " + settings.wifiSsid : "Forgot saved Wi-Fi";
  evCount++;
  srv->send(200, "text/plain", settings.wifiSsid.length() ? "Saved. The reader will join this network next time you start Wi-Fi upload." : "Saved Wi-Fi forgotten.");
}

// Hotspot password: generated once per device and shown on the reader's
// screen. An open hotspot would send everything in the clear, including a home
// Wi-Fi password typed into the upload page. Made here, with the radio already
// on, because that is when the hardware random number generator has entropy.
static_assert(sizeof(AP_PASSWORD) == 1 || (sizeof(AP_PASSWORD) >= 9 && sizeof(AP_PASSWORD) <= 64), "AP_PASSWORD must be empty or 8 to 63 characters");
static void ensureApPass() {
  if (sizeof(AP_PASSWORD) > 1) {  // chosen in config.h
    settings.apPass = AP_PASSWORD;
    return;
  }
  if (apPassValid(settings.apPass.c_str())) return;  // anything else, such as an earlier firmware's, is replaced
  char p[AP_PASS_LEN + 1];
  apPassMake(p, esp_random);
  settings.apPass = p;
  saveSettings();
}

bool webStart() {
  WiFi.persistent(false);
  apMode = true;
  joinFailed = false;
  if (settings.wifiSsid.length()) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str());
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONNECT_MS) delay(100);
    if (WiFi.status() == WL_CONNECTED) {
      apMode = false;
      ipStr = WiFi.localIP().toString();
    } else {
      joinFailed = true;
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
    ensureApPass();
    IPAddress apIP(192, 168, 4, 1);
    WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
    bool ok = WiFi.softAP(AP_SSID, settings.apPass.c_str(), 6, 0, 4);
    delay(300);
    ipStr = WiFi.softAPIP().toString();
    if (!ok) ipStr += " (hotspot failed)";
    WiFi.setSleep(false);
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);
  }
  MDNS.begin(MDNS_NAME);
  MDNS.addService("http", "tcp", 80);
  srv = new WebServer(80);
  static const char* HEADERS[] = {"Origin"};
  srv->collectHeaders(HEADERS, 1);
  srv->on("/", HTTP_GET, handleRoot);
  srv->on("/api/info", HTTP_GET, handleInfo);
  srv->on("/api/books", HTTP_GET, handleBooks);
  srv->on("/api/delete", HTTP_POST, handleDelete);
  srv->on("/api/wifi", HTTP_POST, handleWifi);
  srv->on("/api/upload", HTTP_POST, handleUploadDone, handleUpload);
  srv->onNotFound([]() { srv->send(404, "text/plain", "Not found"); });
  srv->begin();
  lastEv = "";
  lastReq = millis();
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
  if (upFile) upFile.close();
  if (upBuf) { free(upBuf); upBuf = nullptr; }
  MDNS.end();
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}
