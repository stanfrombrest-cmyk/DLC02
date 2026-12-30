#include "storage.h"
#include <Preferences.h>
#include "config.h"

static void getStr(Preferences& p, const char* key, char* dst, size_t n, const char* def) {
  String v = p.getString(key, def);
  strlcpy(dst, v.c_str(), n);
}

void settingsLoad(Settings& s) {
  Preferences p;
  p.begin("dlc02", true);
  getStr(p, "dlcIp", s.dlcIp, sizeof(s.dlcIp), DLC_DEF_IP);
  s.dlcPort   = p.getUShort("dlcPort", DLC_DEF_PORT);
  s.dlcUnit   = p.getUChar("dlcUnit", DLC_DEF_UNIT);
  s.pollMs    = p.getUShort("pollMs", DEF_POLL_MS);
  s.autoScan  = p.getBool("autoScan", true);
  s.useStatic = p.getBool("useStatic", false);
  getStr(p, "pIp",  s.panelIp,   sizeof(s.panelIp),   "");
  getStr(p, "pGw",  s.panelGw,   sizeof(s.panelGw),   "");
  getStr(p, "pMsk", s.panelMask, sizeof(s.panelMask), "255.255.255.0");
  p.end();
}

void settingsSave(const Settings& s) {
  Preferences p;
  p.begin("dlc02", false);
  p.putString("dlcIp", s.dlcIp);
  p.putUShort("dlcPort", s.dlcPort);
  p.putUChar("dlcUnit", s.dlcUnit);
  p.putUShort("pollMs", s.pollMs);
  p.putBool("autoScan", s.autoScan);
  p.putBool("useStatic", s.useStatic);
  p.putString("pIp", s.panelIp);
  p.putString("pGw", s.panelGw);
  p.putString("pMsk", s.panelMask);
  p.end();
}

uint64_t masksLoad(int bus) {
  Preferences p;
  p.begin("dlc02", true);
  uint64_t m = p.getULong64(bus ? "maskB" : "maskA", 0);
  p.end();
  return m;
}

void masksSave(int bus, uint64_t m) {
  Preferences p;
  p.begin("dlc02", false);
  p.putULong64(bus ? "maskB" : "maskA", m);
  p.end();
}

String nameGet(int bus, int addr) {
  Preferences p;
  p.begin("dlc02", true);
  String key = bus ? "nb" : "na";
  key += addr;
  String v = p.getString(key.c_str(), "");   // API Preferences ждёт const char*
  p.end();
  return v;
}

void nameSet(int bus, int addr, const String& n) {
  Preferences p;
  p.begin("dlc02", false);
  String key = bus ? "nb" : "na";
  key += addr;
  if (n.length()) p.putString(key.c_str(), n.substring(0, 31));
  else            p.remove(key.c_str());
  p.end();
}
