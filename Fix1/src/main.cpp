#include <Arduino.h>
#include <ETH.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include "config.h"
#include "mbtcp.h"
#include "dlc02.h"
#include "storage.h"
#include "web_root.h"

// =========================================================================
//  DLC-02 Web Panel — WT32-ETH01
//  Браузер -> (HTTP) -> WT32-ETH01 -> (Modbus TCP :502) -> DLC-02 -> DALI
// =========================================================================

WebServer server(80);
ModbusTCP mb;
Dlc02     dlc;
Settings  cfg;

// ---- состояние ----
bool     relays[4] = {false, false, false, false};
bool     relayValid = false;
uint8_t  lampLvl[2][64];                       // последняя измеренная яркость
bool     lampValid[2][64];
uint64_t masks[2] = {0, 0};                    // бит N = адрес N найден сканом

struct {
  bool     active = false;
  uint8_t  buses = 3;                          // bit0 = шина A, bit1 = шина B
  int8_t   busIdx = -1;                        // 0 = A, 1 = B
  uint8_t  addr = 0;
  uint16_t found[2] = {0, 0};
  uint8_t  fails = 0;
  bool     err = false;
  uint32_t start = 0;
} scan;

uint32_t tRelay = 0, tLamp = 0;
uint16_t rr = 0;                               // round-robin опроса светильников

// =========================================================================
//  Парсер мини-JSON (тела POST-запросов нашего же UI)
// =========================================================================
static int jsonNum(const String& body, const char* key, int def) {
  String pat = String("\"") + key + "\"";
  int i = body.indexOf(pat);
  if (i < 0) return def;
  i = body.indexOf(':', i + pat.length());
  if (i < 0) return def;
  i++;
  while (i < (int)body.length() && (body[i] == ' ' || body[i] == '\t')) i++;
  bool neg = false;
  if (body[i] == '-') { neg = true; i++; }
  long v = 0; bool any = false;
  while (i < (int)body.length() && isdigit((unsigned char)body[i])) {
    v = v * 10 + (body[i] - '0'); i++; any = true;
  }
  return any ? (neg ? -(int)v : (int)v) : def;
}

static String jsonStrVal(const String& body, const char* key) {
  String pat = String("\"") + key + "\"";
  int i = body.indexOf(pat);
  if (i < 0) return "";
  i = body.indexOf(':', i + pat.length());
  if (i < 0) return "";
  i++;
  while (i < (int)body.length() && body[i] == ' ') i++;
  if (body[i] != '"') return "";
  i++;
  String out;
  while (i < (int)body.length() && body[i] != '"') {
    if (body[i] == '\\' && i + 1 < (int)body.length()) {
      i++;
      char c = body[i];
      if (c == 'n') out += '\n';
      else if (c == 't') out += '\t';
      else out += c;
    } else out += body[i];
    i++;
  }
  return out;
}

static String jsonEsc(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else if (c == '\r') o += "\\r";
    else if (c == '\t') o += "\\t";
    else if ((uint8_t)c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04X", c); o += b; }
    else o += c;
  }
  return o;
}

static void sendOk(bool ok, const char* err = nullptr) {
  String o = "{\"ok\":" + String(ok ? "true" : "false");
  if (err) o += ",\"err\":\"" + jsonEsc(String(err)) + "\"";
  o += "}";
  server.send(200, "application/json; charset=utf-8", o);
}

static bool busFromJson(const String& body, uint8_t& busId) {
  String b = jsonStrVal(body, "bus");
  if (b == "a") { busId = DLC_BUS_A; return true; }
  if (b == "b") { busId = DLC_BUS_B; return true; }
  return false;
}

// =========================================================================
//  Сканирование DALI-шины: адресам 0..63 по очереди задаётся QUERY ACTUAL
//  LEVEL (42001 -> 32001). Ответил (status==1) — светильник есть на шине.
// =========================================================================
static void scanFinish() {
  scan.active = false;
  scan.busIdx = -1;
  masksSave(0, masks[0]);
  masksSave(1, masks[1]);
  Serial.printf("[SCAN] завершено: A=%u B=%u, %lu мс\n",
                scan.found[0], scan.found[1], millis() - scan.start);
}

static void scanStep() {
  if (!scan.active) return;
  // Пока DLC-02 недоступен (пауза после неудачи) — ждём, не двигаем адрес
  if (mb.backoffActive()) return;

  if (scan.busIdx < 0) {
    if (scan.buses & 0x01) { scan.busIdx = 0; scan.addr = 0; scan.fails = 0; }
    else if (scan.buses & 0x02) { scan.busIdx = 1; scan.addr = 0; scan.fails = 0; }
    else { scanFinish(); return; }
  }

  uint8_t busId = (scan.busIdx == 0) ? DLC_BUS_A : DLC_BUS_B;
  uint8_t st = 0, val = 0;
  if (dlc.queryGear(busId, scan.addr, DLC_Q_LEVEL, st, val)) {
    scan.fails = 0;
    if (st == 1) {                                     // светильник ответил
      masks[scan.busIdx] |= (1ULL << scan.addr);
      lampLvl[scan.busIdx][scan.addr] = val;
      lampValid[scan.busIdx][scan.addr] = true;
      scan.found[scan.busIdx]++;
    } else {                                           // нет DALI-ответа — адрес пуст
      masks[scan.busIdx] &= ~(1ULL << scan.addr);
      lampValid[scan.busIdx][scan.addr] = false;
    }
  } else {
    if (++scan.fails >= 3) { scan.err = true; scanFinish(); return; }
  }

  scan.addr++;
  if (scan.addr > 63) {
    if (scan.busIdx == 0 && (scan.buses & 0x02)) { scan.busIdx = 1; scan.addr = 0; scan.fails = 0; }
    else scanFinish();
  }
}

static void startScanInternal(uint8_t buses) {
  if (scan.active) return;
  scan.active = true;
  scan.buses = buses;
  scan.busIdx = -1;
  scan.addr = 0;
  scan.found[0] = scan.found[1] = 0;
  scan.fails = 0;
  scan.err = false;
  scan.start = millis();
  Serial.printf("[SCAN] старт (шины: %s%s)\n", (buses & 1) ? "A" : "", (buses & 2) ? "B" : "");
}

// =========================================================================
//  Фоновый опрос
// =========================================================================
static void relayPoll() {
  if (millis() - tRelay < cfg.pollMs) return;
  tRelay = millis();
  if (mb.backoffActive()) return;
  if (dlc.readRelays(relays)) relayValid = true;
  else if (mb.online()) relayValid = false;   // отвечал, но не на этот раз
}

static void lampPoll() {
  if (scan.active) return;
  if (millis() - tLamp < LAMP_POLL_MS) return;
  tLamp = millis();
  if (mb.backoffActive()) return;
  for (uint16_t k = 0; k < 128; k++) {
    uint16_t i = (rr + k) % 128;
    uint8_t bi = i / 64, ad = i % 64;
    if (masks[bi] & (1ULL << ad)) {
      rr = (i + 1) % 128;
      uint8_t st = 0, val = 0;
      if (dlc.queryGear(bi == 0 ? DLC_BUS_A : DLC_BUS_B, ad, DLC_Q_LEVEL, st, val) && st == 1) {
        lampLvl[bi][ad] = val;
        lampValid[bi][ad] = true;
      } else if (mb.online()) {
        lampValid[bi][ad] = false;
      }
      return;                                 // один светильник за цикл
    }
  }
}

// =========================================================================
//  HTTP-обработчики
// =========================================================================
static void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", INDEX_HTML, strlen_P(INDEX_HTML));
}

static void handleStatus() {
  String o;
  o.reserve(3600);
  o += "{\"online\":"; o += mb.online() ? "true" : "false";
  o += ",\"ip\":\"" + (ETH.localIP()[0] ? ETH.localIP().toString() : String("")) + "\"";
  o += ",\"dip\":\"" + jsonEsc(String(cfg.dlcIp)) + "\",\"dport\":" + String(cfg.dlcPort);
  o += ",\"unit\":" + String(cfg.dlcUnit);
  o += ",\"pollMs\":" + String(cfg.pollMs);
  o += ",\"relays\":[" + String(relays[0]) + "," + String(relays[1]) + "," +
        String(relays[2]) + "," + String(relays[3]) + "]";
  o += ",\"relayValid\":" + String(relayValid ? "true" : "false");

  for (int b = 0; b < 2; b++) {
    o += (b == 0) ? ",\"masks\":{\"a\":[" : ",\"b\":[";
    for (int a = 0; a < 64; a++) {
      if (a) o += ',';
      o += String((unsigned long)((masks[b] >> a) & 1ULL));
    }
    o += ']';
    if (b == 0) continue;
    o += '}';
  }
  for (int b = 0; b < 2; b++) {
    o += (b == 0) ? ",\"lamps\":{\"a\":[" : ",\"b\":[";
    for (int a = 0; a < 64; a++) {
      if (a) o += ',';
      if (!((masks[b] >> a) & 1ULL)) o += "-1";
      else if (!lampValid[b][a])     o += "-2";
      else o += String(lampLvl[b][a]);
    }
    o += ']';
    if (b == 0) continue;
    o += '}';
  }

  // прогресс сканирования
  uint32_t total = ((scan.buses & 1) ? 64 : 0) + ((scan.buses & 2) ? 64 : 0);
  uint32_t done = total;
  if (scan.active) {
    if (scan.busIdx == 0) done = scan.addr;
    else if (scan.busIdx == 1) done = ((scan.buses & 1) ? 64 : 0) + scan.addr;
    else done = 0;
  }
  o += ",\"scan\":{\"active\":" + String(scan.active ? "true" : "false");
  o += ",\"err\":" + String(scan.err ? "true" : "false");
  o += ",\"bus\":" + String(scan.busIdx < 0 ? 0 : (scan.busIdx == 0 ? DLC_BUS_A : DLC_BUS_B));
  o += ",\"addr\":" + String(scan.addr);
  o += ",\"foundA\":" + String(scan.found[0]);
  o += ",\"foundB\":" + String(scan.found[1]);
  o += ",\"progress\":" + String(total ? (int)(done * 100 / total) : 0);
  o += "}}";

  server.send(200, "application/json; charset=utf-8", o);
}

static void handleConfigGet() {
  String o;
  o.reserve(2048);
  o += "{\"dlcIp\":\"" + jsonEsc(String(cfg.dlcIp)) + "\"";
  o += ",\"dlcPort\":" + String(cfg.dlcPort);
  o += ",\"dlcUnit\":" + String(cfg.dlcUnit);
  o += ",\"pollMs\":" + String(cfg.pollMs);
  o += ",\"autoScan\":" + String(cfg.autoScan ? "true" : "false");
  o += ",\"useStatic\":" + String(cfg.useStatic ? "true" : "false");
  o += ",\"panelIp\":\"" + jsonEsc(String(cfg.panelIp)) + "\"";
  o += ",\"panelGw\":\"" + jsonEsc(String(cfg.panelGw)) + "\"";
  o += ",\"panelMask\":\"" + jsonEsc(String(cfg.panelMask)) + "\"";
  o += ",\"panelIpNow\":\"" + (ETH.localIP()[0] ? ETH.localIP().toString() : String("")) + "\"";
  o += ",\"names\":{";
  bool first = true;
  for (int b = 0; b < 2; b++) {
    for (int a = 0; a < 64; a++) {
      String n = nameGet(b, a);
      if (!n.length()) continue;
      if (!first) o += ',';
      first = false;
      o += (b ? "\"b" : "\"a");
      o += String(a);
      o += "\":\"";
      o += jsonEsc(n);
      o += "\"";
    }
  }
  o += "}}";
  server.send(200, "application/json; charset=utf-8", o);
}

static void handleConfigPost() {
  String body = server.arg("plain");
  String ipS = jsonStrVal(body, "dlcIp");
  if (ipS.length()) {
    IPAddress test;
    if (!test.fromString(ipS)) { sendOk(false, "Некорректный IP DLC-02"); return; }
    strlcpy(cfg.dlcIp, ipS.c_str(), sizeof(cfg.dlcIp));
  }
  int port = jsonNum(body, "dlcPort", cfg.dlcPort);
  if (port >= 1 && port <= 65535) cfg.dlcPort = port;
  int unit = jsonNum(body, "dlcUnit", cfg.dlcUnit);
  if (unit >= 1 && unit <= 255) cfg.dlcUnit = unit;
  int poll = jsonNum(body, "pollMs", cfg.pollMs);
  if (poll >= 200 && poll <= 60000) cfg.pollMs = poll;
  cfg.autoScan = jsonNum(body, "autoScan", cfg.autoScan ? 1 : 0) != 0;
  cfg.useStatic = jsonNum(body, "useStatic", cfg.useStatic ? 1 : 0) != 0;
  String pIp = jsonStrVal(body, "panelIp");  strlcpy(cfg.panelIp, pIp.c_str(), sizeof(cfg.panelIp));
  String pGw = jsonStrVal(body, "panelGw");  strlcpy(cfg.panelGw, pGw.c_str(), sizeof(cfg.panelGw));
  String pMs = jsonStrVal(body, "panelMask");
  if (pMs.length()) strlcpy(cfg.panelMask, pMs.c_str(), sizeof(cfg.panelMask));

  settingsSave(cfg);
  IPAddress nip;
  if (nip.fromString(cfg.dlcIp)) mb.setTarget(nip, cfg.dlcPort, cfg.dlcUnit);
  Serial.printf("[CFG] DLC-02 -> %s:%u unit=%u\n", cfg.dlcIp, cfg.dlcPort, cfg.dlcUnit);
  sendOk(true);
}

static void handleLamp() {          // установка яркости 0-254
  String body = server.arg("plain");
  uint8_t busId;
  if (!busFromJson(body, busId)) { sendOk(false, "bus = a|b"); return; }
  int addr = jsonNum(body, "addr", -1);
  int level = jsonNum(body, "level", -1);
  if (addr < 0 || addr > 63 || level < 0 || level > 254) { sendOk(false, "addr 0-63, level 0-254"); return; }
  uint8_t bi = (busId == DLC_BUS_A) ? 0 : 1;
  bool ok = dlc.gearLevel(busId, (uint8_t)addr, (uint8_t)level);
  if (ok) { lampLvl[bi][addr] = level; lampValid[bi][addr] = true; }
  sendOk(ok, ok ? nullptr : "Нет связи с DLC-02");
}

static void handleLampPower() {     // DALI ON/OFF
  String body = server.arg("plain");
  uint8_t busId;
  if (!busFromJson(body, busId)) { sendOk(false, "bus = a|b"); return; }
  int addr = jsonNum(body, "addr", -1);
  int on = jsonNum(body, "on", -1);
  if (addr < 0 || addr > 63 || on < 0 || on > 1) { sendOk(false, "addr 0-63, on 0|1"); return; }
  uint8_t bi = (busId == DLC_BUS_A) ? 0 : 1;
  bool ok = dlc.gearOnOff(busId, (uint8_t)addr, on != 0);
  int lvl = -1;
  uint8_t st = 0, val = 0;
  if (ok && dlc.queryGear(busId, (uint8_t)addr, DLC_Q_LEVEL, st, val) && st == 1) {
    lampLvl[bi][addr] = val; lampValid[bi][addr] = true; lvl = val;
  }
  String o = "{\"ok\":" + String(ok ? "true" : "false");
  if (ok) o += ",\"level\":" + String(lvl);
  else o += ",\"err\":\"Нет связи с DLC-02\"";
  o += "}";
  server.send(200, "application/json; charset=utf-8", o);
}

static void handleRelay() {
  String body = server.arg("plain");
  int idx = jsonNum(body, "idx", -1);
  int on = jsonNum(body, "on", -1);
  if (idx < 0 || idx > 3 || on < 0 || on > 1) { sendOk(false, "idx 0-3, on 0|1"); return; }
  relays[idx] = on != 0;
  bool ok = dlc.writeRelays(relays);
  if (ok) relayValid = true;
  sendOk(ok, ok ? nullptr : "Нет связи с DLC-02");
}

static void handleRelayAll() {
  String body = server.arg("plain");
  int on = jsonNum(body, "on", -1);
  if (on < 0 || on > 1) { sendOk(false, "on 0|1"); return; }
  for (int i = 0; i < 4; i++) relays[i] = on != 0;
  bool ok = dlc.writeRelays(relays);
  if (ok) relayValid = true;
  sendOk(ok, ok ? nullptr : "Нет связи с DLC-02");
}

static void handleGroup() {         // группа 0..15 (адрес 0x80|g)
  String body = server.arg("plain");
  uint8_t busId;
  if (!busFromJson(body, busId)) { sendOk(false, "bus = a|b"); return; }
  int group = jsonNum(body, "group", -1);
  if (group < 0 || group > 15) { sendOk(false, "group 0-15"); return; }
  int level = jsonNum(body, "level", -1);
  int on = jsonNum(body, "on", -1);
  bool ok = false;
  if (level >= 0 && level <= 254)      ok = dlc.gearLevel(busId, DLC_GROUP_FLAG | group, level);
  else if (on == 0 || on == 1)         ok = dlc.gearOnOff(busId, DLC_GROUP_FLAG | group, on != 0);
  else { sendOk(false, "on или level"); return; }
  sendOk(ok, ok ? nullptr : "Нет связи с DLC-02");
}

static void handleBcast() {         // broadcast 0xFF
  String body = server.arg("plain");
  String bus = jsonStrVal(body, "bus");
  int level = jsonNum(body, "level", -1);
  int on = jsonNum(body, "on", -1);
  int scene = jsonNum(body, "scene", -1);
  bool ok = true;
  uint8_t n = 0;
  if (bus == "a" || bus == "ab") {
    n++;
    if (scene >= 0) ok &= dlc.gearScene(DLC_BUS_A, DLC_ADDR_BROADCAST, scene);
    else if (level >= 0) ok &= dlc.gearLevel(DLC_BUS_A, DLC_ADDR_BROADCAST, level);
    else if (on == 0 || on == 1) ok &= dlc.gearOnOff(DLC_BUS_A, DLC_ADDR_BROADCAST, on != 0);
    else ok = false;
  }
  if (bus == "b" || bus == "ab") {
    n++;
    if (scene >= 0) ok &= dlc.gearScene(DLC_BUS_B, DLC_ADDR_BROADCAST, scene);
    else if (level >= 0) ok &= dlc.gearLevel(DLC_BUS_B, DLC_ADDR_BROADCAST, level);
    else if (on == 0 || on == 1) ok &= dlc.gearOnOff(DLC_BUS_B, DLC_ADDR_BROADCAST, on != 0);
    else ok = false;
  }
  if (!n) { sendOk(false, "bus = a|b|ab"); return; }
  sendOk(ok, ok ? nullptr : "Нет связи с DLC-02");
}

static void handleScan() {
  String body = server.arg("plain");
  String buses = jsonStrVal(body, "buses");
  uint8_t mask = 0;
  if (buses.indexOf('a') >= 0) mask |= 1;
  if (buses.indexOf('b') >= 0) mask |= 2;
  if (!mask) { sendOk(false, "Выберите шины a/b"); return; }
  if (scan.active) { sendOk(false, "Сканирование уже идёт"); return; }
  startScanInternal(mask);
  sendOk(true);
}

static void handleMaskClear() {
  String body = server.arg("plain");
  String bus = jsonStrVal(body, "bus");
  bool a = (bus.indexOf('a') >= 0), b = (bus.indexOf('b') >= 0);
  if (a || bus.isEmpty()) { masks[0] = 0; masksSave(0, 0); for (int i = 0; i < 64; i++) lampValid[0][i] = false; }
  if (b || bus.isEmpty()) { masks[1] = 0; masksSave(1, 0); for (int i = 0; i < 64; i++) lampValid[1][i] = false; }
  sendOk(true);
}

static void handleName() {
  String body = server.arg("plain");
  uint8_t busId;
  if (!busFromJson(body, busId)) { sendOk(false, "bus = a|b"); return; }
  int addr = jsonNum(body, "addr", -1);
  if (addr < 0 || addr > 63) { sendOk(false, "addr 0-63"); return; }
  String n = jsonStrVal(body, "name");
  nameSet(busId == DLC_BUS_A ? 0 : 1, addr, n);
  sendOk(true);
}

static void handleRaw() {
  String body = server.arg("plain");
  Dlc02::RawReq rq;
  rq.bus = jsonNum(body, "bus", 1);
  if (rq.bus != DLC_BUS_A && rq.bus != DLC_BUS_B) { sendOk(false, "bus 1|2"); return; }
  uint8_t flags = 0;
  if (jsonNum(body, "useD0", 0)) flags |= 0x01;
  if (jsonNum(body, "useD1", 0)) flags |= 0x02;
  if (jsonNum(body, "useD2", 0)) flags |= 0x04;
  if (jsonNum(body, "useDT", 0)) flags |= 0x08;
  if (jsonNum(body, "twice", 0)) flags |= 0x10;
  rq.flags = flags;
  rq.mode = jsonNum(body, "mode", 0) ? 1 : 0;
  rq.hi = jsonNum(body, "hi", 0) & 0xFF;
  rq.mi = jsonNum(body, "mi", 0) & 0xFF;
  rq.lo = jsonNum(body, "lo", 0) & 0xFF;
  rq.dtr0 = jsonNum(body, "dtr0", 0) & 0xFF;
  rq.dtr1 = jsonNum(body, "dtr1", 0) & 0xFF;
  rq.dtr2 = jsonNum(body, "dtr2", 0) & 0xFF;
  rq.devType = jsonNum(body, "devType", 0) & 0xFF;

  uint8_t st = 0, hi = 0, mi = 0, lo = 0;
  bool ok = dlc.rawDali(rq, st, hi, mi, lo);
  String o = "{\"ok\":" + String(ok ? "true" : "false");
  if (ok) {
    o += ",\"status\":" + String(st);
    o += ",\"b\":[" + String(hi) + "," + String(mi) + "," + String(lo) + "]";
  } else {
    o += ",\"err\":\"Нет связи с DLC-02\"";
  }
  o += "}";
  server.send(200, "application/json; charset=utf-8", o);
}

static void handleReboot() {
  server.send(200, "application/json; charset=utf-8", "{\"ok\":true}");
  Serial.println("[SYS] Перезагрузка...");
  delay(400);
  ESP.restart();
}

static void setupRoutes() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/config", HTTP_GET, handleConfigGet);
  server.on("/api/config", HTTP_POST, handleConfigPost);
  server.on("/api/lamp", HTTP_POST, handleLamp);
  server.on("/api/lampPower", HTTP_POST, handleLampPower);
  server.on("/api/relay", HTTP_POST, handleRelay);
  server.on("/api/relayAll", HTTP_POST, handleRelayAll);
  server.on("/api/group", HTTP_POST, handleGroup);
  server.on("/api/bcast", HTTP_POST, handleBcast);
  server.on("/api/scan", HTTP_POST, handleScan);
  server.on("/api/maskClear", HTTP_POST, handleMaskClear);
  server.on("/api/name", HTTP_POST, handleName);
  server.on("/api/raw", HTTP_POST, handleRaw);
  server.on("/api/reboot", HTTP_POST, handleReboot);
  server.onNotFound([]() {
    server.send(404, "application/json", "{\"ok\":false,\"err\":\"not found\"}");
  });
}

// =========================================================================
//  Setup / Loop
// =========================================================================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n[DLC02] Панель управления запускается...");

  settingsLoad(cfg);
  masks[0] = masksLoad(0);
  masks[1] = masksLoad(1);

  // --- Ethernet ---
  ETH.begin(ETH_PHY_ADDR, ETH_PHY_POWER, ETH_PHY_MDC, ETH_PHY_MDIO, ETH_PHY_TYPE, ETH_CLK_MODE);
  ETH.setHostname("dlc02-panel");

  IPAddress ip, gw, msk;
  if (cfg.useStatic && ip.fromString(cfg.panelIp) && msk.fromString(cfg.panelMask)) {
    if (!gw.fromString(cfg.panelGw)) gw = ip;
    ETH.config(ip, gw, msk, gw);
    Serial.printf("[NET] Статический IP: %s\n", cfg.panelIp);
  }

  // ждём линк и IP до 15 с
  uint32_t t0 = millis();
  while (millis() - t0 < 15000 && ETH.localIP()[0] == 0) delay(100);
  if (ETH.localIP()[0] == 0 && !cfg.useStatic) {
    Serial.println("[NET] DHCP не ответил — аварийный статический IP");
    ip.fromString(PANEL_FALLBACK_IP);
    gw.fromString(PANEL_FALLBACK_GW);
    msk.fromString(PANEL_FALLBACK_MASK);
    ETH.config(ip, gw, msk, gw);
    delay(500);
  }
  Serial.printf("[NET] Панель: %s\n", ETH.localIP().toString().c_str());

  if (MDNS.begin("dlc02")) {
    MDNS.addService("http", "tcp", 80);
    Serial.println("[NET] mDNS: http://dlc02.local/");
  }

  // --- Modbus клиент ---
  IPAddress dlcIp;
  if (!dlcIp.fromString(cfg.dlcIp)) dlcIp.fromString(DLC_DEF_IP);
  mb.setTarget(dlcIp, cfg.dlcPort, cfg.dlcUnit);
  dlc.begin(&mb);
  Serial.printf("[MB] DLC-02: %s:%u unit=%u\n", cfg.dlcIp, cfg.dlcPort, cfg.dlcUnit);

  setupRoutes();
  server.begin();

  if (cfg.autoScan) startScanInternal(0x03);
}

void loop() {
  server.handleClient();
  scanStep();
  lampPoll();
  relayPoll();
}
