#pragma once
#include <Arduino.h>
#include "mbtcp.h"

// =========================================================================
//  Драйвер Mean Well DLC-02 по Modbus TCP.
//  Карта регистров — из официального мануала DLC-02-E (разд. 5, стр. 151–166).
//  ВАЖНО: DLC-02 использует номера регистров напрямую как адрес PDU
//  (33001 -> 0x80E9), без стандартного смещения «-1».
// =========================================================================

// PDU-адреса регистров
#define DLC_REG_RELAY_R   33001  // FC03: статус реле, 4 рег. (реле 1..4 = старшие байты слов)
#define DLC_REG_RELAY_W   43001  // FC10: управление реле, 4 рег. (0x0100 = вкл, 0x0000 = выкл)
#define DLC_REG_GEAR_W    41001  // FC10: команда светильнику, 4 рег. (8 байт)
#define DLC_REG_QUERY_W   42001  // FC17: запрос к светильнику, 2 рег. (4 байта)
#define DLC_REG_QUERY_R   32001  // FC17: ответ на запрос, 4 рег. (8 байт)
#define DLC_REG_RAW_W     40001  // FC17: прозрачная передача DALI, 6 рег. (12 байт)
#define DLC_REG_RAW_R     30001  // FC17: ответ DALI, 4 рег. (8 байт)

#define DLC_BUS_A 1
#define DLC_BUS_B 2

// Адресный байт для 41001/42001
#define DLC_ADDR_BROADCAST 0xFF   // broadcast «с адресом» (по мануалу)
#define DLC_ADDR_BCAST_NOA 0xFD   // broadcast «без адреса»
#define DLC_GROUP_FLAG     0x80   // группа: 0x80 | номер (0..15)

// Функция (Byte 2) для 41001
#define DLC_F_ONOFF   1            // Byte3: 0=выкл 1=вкл
#define DLC_F_LEVEL   2            // Byte3: яркость 0-254
#define DLC_F_SCENE   3            // Byte3: сцена 0-15
#define DLC_F_LOCK    4            // Byte3: 0=отпустить датчики, 1=заблокировать
#define DLC_F_COLOUR  5            // Byte3: тип цвета, Byte4-7: значение

// Выбор запроса (Byte 3) для 42001
#define DLC_Q_LEVEL     1          // текущая яркость 0-254
#define DLC_Q_STATUS    2          // статус: bit0 авария ПРА, bit1 лампа, bit2 свет горит
#define DLC_Q_CTYPE     3
#define DLC_Q_CT        4
#define DLC_Q_CT_WARM   5
#define DLC_Q_CT_COOL   6
#define DLC_Q_RGB       7
#define DLC_Q_RGBW      8

class Dlc02 {
public:
  void begin(ModbusTCP* mb) { _mb = mb; }
  bool online() { return _mb && _mb->online(); }

  // ---- Реле ----
  bool readRelays(bool r[4]);
  bool writeRelays(const bool r[4]);            // пишет все 4 разом (регистр 43001 — блок)

  // ---- Светильники / группы / broadcast ----
  // addrByte: короткий адрес 0-63, группа 0x80|g, broadcast 0xFF
  bool gearOnOff(uint8_t bus, uint8_t addrByte, bool on);
  bool gearLevel(uint8_t bus, uint8_t addrByte, uint8_t level);  // 0-254 (0 = темнота)
  bool gearScene(uint8_t bus, uint8_t addrByte, uint8_t scene);  // 0-15

  // Запрос к светильнику: sel — DLC_Q_*. Возвращает status (0 = нет DALI-ответа,
  // 1 = ок) и value (для DLC_Q_LEVEL — яркость 0-254).
  bool queryGear(uint8_t bus, uint8_t addrByte, uint8_t sel, uint8_t& status, uint8_t& value);

  // ---- Прозрачная передача любой DALI-команды (регистры 40001/30001) ----
  struct RawReq {
    uint8_t bus;        // 1 = A, 2 = B
    uint8_t flags;      // bit0=DTR0 перед командой, bit1=DTR1, bit2=DTR2,
                        // bit3=отправить Device Type, bit4=отправить дважды
    uint8_t mode;       // 0 = 16-бит (DATA_MI,DATA_LO), 1 = 24-бит (DATA_HI,MI,LO)
    uint8_t hi, mi, lo; // сама DALI-посылка
    uint8_t dtr0, dtr1, dtr2;
    uint8_t devType;    // Device Type 1-8
  };
  bool rawDali(const RawReq& rq, uint8_t& status, uint8_t& hi, uint8_t& mi, uint8_t& lo);

private:
  bool ctrlGear(uint8_t bus, uint8_t addrByte, uint8_t feature, uint8_t value);
  ModbusTCP* _mb = nullptr;
  uint8_t    _serial = 0;
};
