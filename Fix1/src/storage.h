#pragma once
#include <Arduino.h>
#include "config.h"   // DLC_DEF_IP, DLC_DEF_PORT, DEF_POLL_MS нужны для Settings по умолчанию

// =========================================================================
//  Настройки, результаты сканирования и имена светильников (NVS flash)
// =========================================================================
struct Settings {
  char    dlcIp[16]   = DLC_DEF_IP;
  uint16_t dlcPort    = DLC_DEF_PORT;
  uint8_t  dlcUnit    = DLC_DEF_UNIT;
  uint16_t pollMs     = DEF_POLL_MS;
  bool     autoScan   = true;     // сканировать шины при старте
  bool     useStatic  = false;    // статический IP панели (иначе DHCP)
  char     panelIp[16]   = "";
  char     panelGw[16]   = "";
  char     panelMask[16] = "255.255.255.0";
};

void     settingsLoad(Settings& s);
void     settingsSave(const Settings& s);

uint64_t masksLoad(int bus);              // бит N = адрес N найден при скане
void     masksSave(int bus, uint64_t m);

String   nameGet(int bus, int addr);      // имя светильника ("" если не задано)
void     nameSet(int bus, int addr, const String& n);
