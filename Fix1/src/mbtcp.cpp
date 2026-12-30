#include "mbtcp.h"
#include "config.h"

void ModbusTCP::setTarget(const IPAddress& ip, uint16_t port, uint8_t unit) {
  _ip = ip; _port = port; _unit = unit;
  _cli.stop();
  _online = false;
  _lastFailMs = 0;
}

bool ModbusTCP::backoffActive() const {
  return _lastFailMs && (uint32_t)(millis() - _lastFailMs) < MB_BACKOFF_MS;
}

bool ModbusTCP::connect() {
  _cli.stop();
  delay(2);
  return _cli.connect(_ip, _port);
}

// DLC-02 требует паузу между запросами: min request period 100 мс (мануал 5.1)
void ModbusTCP::throttle() {
  uint32_t now = millis();
  if (_lastReqMs && (uint32_t)(now - _lastReqMs) < MB_MIN_PERIOD_MS) {
    delay(MB_MIN_PERIOD_MS - (now - _lastReqMs));
  }
  _lastReqMs = millis();
}

bool ModbusTCP::transact(uint8_t* req, size_t reqLen, uint8_t* resp, size_t respMax,
                         size_t& respLen, uint32_t tmo, bool retry) {
  respLen = 0;

  // После неудачи связи делаем паузу, чтобы не блокировать цикл на секунды
  if (backoffActive()) return false;

  for (uint8_t attempt = 0; attempt < (retry ? 2u : 1u); attempt++) {
    throttle();

    if (!_cli.connected() && !connect()) {
      _cli.stop(); _online = false; _lastFailMs = millis();
      continue;
    }

    _tid++;
    req[0] = _tid >> 8; req[1] = _tid & 0xFF;
    req[2] = 0;         req[3] = 0;                  // Protocol ID = 0
    uint16_t mbapLen = (uint16_t)(reqLen - 6);
    req[4] = mbapLen >> 8; req[5] = mbapLen & 0xFF;
    req[6] = _unit;                                      // DLC-02: всегда 0xFF

    if (_cli.write(req, reqLen) != reqLen) {
      _cli.stop(); _online = false; _lastFailMs = millis();
      continue;
    }

    // Чтение ответа с дедлайном (WiFiClient::setTimeout ненадёжен по единицам,
    // поэтому читаем вручную с millis()-контролем)
    uint32_t deadline = millis() + tmo;
    uint8_t hdr[6];
    size_t got = 0;
    bool ok = true;
    while (got < sizeof(hdr)) {
      if (!_cli.connected() && !_cli.available()) { ok = false; break; }
      int n = _cli.read(hdr + got, sizeof(hdr) - got);
      if (n > 0) got += (size_t)n;
      else if ((uint32_t)millis() > deadline) { ok = false; break; }
      else delay(1);
    }
    if (!ok) { _cli.stop(); _online = false; _lastFailMs = millis(); continue; }

    uint16_t rTid = ((uint16_t)hdr[0] << 8) | hdr[1];
    uint16_t rLen = ((uint16_t)hdr[4] << 8) | hdr[5];
    if (rTid != _tid || rLen < 2 || rLen > (uint16_t)(respMax + 1)) {
      _cli.stop(); _online = false; _lastFailMs = millis();
      continue;
    }

    size_t bodyLen = rLen - 1;                 // fc + data (unit уже прочитан в hdr)
    got = 0; ok = true;
    while (got < bodyLen) {
      if (!_cli.connected() && !_cli.available()) { ok = false; break; }
      int n = _cli.read(resp + got, bodyLen - got);
      if (n > 0) got += (size_t)n;
      else if ((uint32_t)millis() > deadline) { ok = false; break; }
      else delay(1);
    }
    if (!ok) { _cli.stop(); _online = false; _lastFailMs = millis(); continue; }

    // Связь есть
    _online = true; _lastOkMs = millis(); _lastFailMs = 0; _txCount++;
    respLen = bodyLen;
    if (resp[0] & 0x80) { _errCount++; return false; }  // Modbus-исключение
    return true;
  }
  return false;
}

bool ModbusTCP::readHolding(uint16_t addr, uint16_t qty, uint16_t* out,
                            uint32_t tmo, bool retry) {
  uint8_t req[12];
  uint8_t resp[260];
  size_t respLen = 0;
  req[7] = 0x03;
  req[8] = addr >> 8;  req[9] = addr & 0xFF;
  req[10] = qty >> 8;  req[11] = qty & 0xFF;
  if (!transact(req, 12, resp, sizeof(resp), respLen, tmo, retry)) return false;
  if (resp[0] != 0x03 || resp[1] != (uint8_t)(qty * 2)) return false;
  for (uint16_t i = 0; i < qty; i++)
    out[i] = ((uint16_t)resp[2 + i * 2] << 8) | resp[3 + i * 2];
  return true;
}

bool ModbusTCP::writeRegs(uint16_t addr, const uint16_t* vals, uint16_t qty,
                          uint32_t tmo, bool retry) {
  uint8_t req[260];
  uint8_t resp[8];
  size_t respLen = 0;
  req[7] = 0x10;
  req[8] = addr >> 8;  req[9] = addr & 0xFF;
  req[10] = qty >> 8;  req[11] = qty & 0xFF;
  req[12] = (uint8_t)(qty * 2);
  for (uint16_t i = 0; i < qty; i++) {
    req[13 + i * 2] = vals[i] >> 8;
    req[14 + i * 2] = vals[i] & 0xFF;
  }
  if (!transact(req, (size_t)(13 + qty * 2), resp, sizeof(resp), respLen, tmo, retry)) return false;
  if (resp[0] != 0x10) return false;
  return true;
}

bool ModbusTCP::readWriteRegs(uint16_t rAddr, uint16_t rQty,
                              uint16_t wAddr, const uint16_t* wVals, uint16_t wQty,
                              uint16_t* out, uint32_t tmo, bool retry) {
  uint8_t req[256];
  uint8_t resp[260];
  size_t respLen = 0;
  req[7] = 0x17;
  req[8] = rAddr >> 8;  req[9] = rAddr & 0xFF;
  req[10] = rQty >> 8;  req[11] = rQty & 0xFF;
  req[12] = wAddr >> 8; req[13] = wAddr & 0xFF;
  req[14] = wQty >> 8;  req[15] = wQty & 0xFF;
  req[16] = (uint8_t)(wQty * 2);
  for (uint16_t i = 0; i < wQty; i++) {
    req[17 + i * 2] = wVals[i] >> 8;
    req[18 + i * 2] = wVals[i] & 0xFF;
  }
  if (!transact(req, (size_t)(17 + wQty * 2), resp, sizeof(resp), respLen, tmo, retry)) return false;
  if (resp[0] != 0x17 || resp[1] != (uint8_t)(rQty * 2)) return false;
  for (uint16_t i = 0; i < rQty; i++)
    out[i] = ((uint16_t)resp[2 + i * 2] << 8) | resp[3 + i * 2];
  return true;
}
