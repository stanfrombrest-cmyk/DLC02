#pragma once
#include <Arduino.h>
#include <WiFiClient.h>

// =========================================================================
//  Минимальный Modbus TCP-клиент (FC03, FC10, FC17) поверх WiFiClient.
//  Работает и по Ethernet (ETH.h), и по Wi-Fi — стек общий.
// =========================================================================
class ModbusTCP {
public:
  void setTarget(const IPAddress& ip, uint16_t port, uint8_t unit);

  bool online() const { return _online; }          // жив ли DLC-02 (последняя транзакция)
  bool backoffActive() const;                      // идёт пауза после неудачи (не реально проверяем связь)
  uint32_t txCount() const { return _txCount; }
  uint32_t errCount() const { return _errCount; }

  // FC03 — чтение holding-регистров
  bool readHolding(uint16_t addr, uint16_t qty, uint16_t* out,
                   uint32_t tmo = 400, bool retry = true);
  // FC10 — запись нескольких регистров
  bool writeRegs(uint16_t addr, const uint16_t* vals, uint16_t qty,
                 uint32_t tmo = 800, bool retry = true);
  // FC17 — чтение и запись в одном пакете (так требует DLC-02 для 42001/40001)
  bool readWriteRegs(uint16_t rAddr, uint16_t rQty,
                     uint16_t wAddr, const uint16_t* wVals, uint16_t wQty,
                     uint16_t* out, uint32_t tmo = 1200, bool retry = true);

private:
  bool connect();
  void throttle();
  bool transact(uint8_t* req, size_t reqLen, uint8_t* resp, size_t respMax,
                size_t& respLen, uint32_t tmo, bool retry);

  WiFiClient _cli;
  IPAddress  _ip;
  uint16_t   _port = 502;
  uint8_t    _unit = 0xFF;
  uint16_t   _tid = 0;
  uint32_t   _lastReqMs = 0;
  uint32_t   _lastOkMs = 0;
  uint32_t   _lastFailMs = 0;
  bool       _online = false;
  uint32_t   _txCount = 0;
  uint32_t   _errCount = 0;
};
