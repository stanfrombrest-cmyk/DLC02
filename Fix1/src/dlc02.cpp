#include "dlc02.h"
#include "config.h"

// =========================================================================
//  Формат байтов в регистрах (все слова передаются старшим байтом вперёд):
//
//  41001..41004 (команда светильнику, 8 байт):
//    B0=шина(1=A,2=B) B1=адрес(0-63/0x80|g/0xFF) B2=функция B3=значение B4-7=цвет
//
//  42001..42002 (запрос, 4 байта):
//    B0=серийный номер B1=шина B2=адрес B3=что_запросить
//
//  32001..32004 (ответ на запрос, 8 байт):
//    B0=серийный B1=шина B2=адрес B3=статус(0=NO,1=OK,7=ошибка) B4=значение B5-7=расширение
//
//  43001..43004 и 33001..33004 (реле, 8 байт = 4 слова):
//    старший байт слова N = состояние реле N (0x0100=вкл) — поэтому в Modbus Poll
//    «переключение реле 0 <-> 256»
//
//  40001..40006 (прозрачный DALI, 12 байт):
//    B0=0x12 B1=серийный B2=шина B3=флаги B4=режим B5-7=данные B8-10=DTR0-2 B11=тип
//  30001..30004 (ответ DALI, 8 байт):
//    B0=0x12 B1=серийный B2=шина B3=статус(0=NO,1=OK8,2=OK16,3=OK24,7=ошибка) B4-7=ответ
// =========================================================================

bool Dlc02::ctrlGear(uint8_t bus, uint8_t addrByte, uint8_t feature, uint8_t value) {
  uint16_t w[4] = {
    (uint16_t)((bus << 8) | addrByte),          // 41001: шина + адрес
    (uint16_t)((feature << 8) | value),         // 41002: функция + значение
    0,                                          // 41003: цвет (hi)
    0                                           // 41004: цвет (lo)
  };
  return _mb->writeRegs(DLC_REG_GEAR_W, w, 4, MB_TIMEOUT_CTRL);
}

bool Dlc02::gearOnOff(uint8_t bus, uint8_t addrByte, bool on) {
  return ctrlGear(bus, addrByte, DLC_F_ONOFF, on ? 1 : 0);
}

bool Dlc02::gearLevel(uint8_t bus, uint8_t addrByte, uint8_t level) {
  if (level > 254) level = 254;               // 255 = MASK по DALI — не используем
  return ctrlGear(bus, addrByte, DLC_F_LEVEL, level);
}

bool Dlc02::gearScene(uint8_t bus, uint8_t addrByte, uint8_t scene) {
  return ctrlGear(bus, addrByte, DLC_F_SCENE, scene & 0x0F);
}

bool Dlc02::readRelays(bool r[4]) {
  uint16_t w[4];
  if (!_mb->readHolding(DLC_REG_RELAY_R, 4, w, MB_TIMEOUT_RELAY)) return false;
  for (int i = 0; i < 4; i++) r[i] = ((w[i] >> 8) & 0xFF) != 0;
  return true;
}

bool Dlc02::writeRelays(const bool r[4]) {
  uint16_t w[4];
  for (int i = 0; i < 4; i++) w[i] = r[i] ? 0x0100 : 0x0000;
  return _mb->writeRegs(DLC_REG_RELAY_W, w, 4, MB_TIMEOUT_CTRL);
}

bool Dlc02::queryGear(uint8_t bus, uint8_t addrByte, uint8_t sel, uint8_t& status, uint8_t& value) {
  if (++_serial == 0) _serial = 1;
  uint16_t wq[2] = {
    (uint16_t)((_serial << 8) | bus),           // 42001: серийный номер + шина
    (uint16_t)((addrByte << 8) | sel)           // 42002: адрес + что запрашиваем
  };
  uint16_t a[4];
  if (!_mb->readWriteRegs(DLC_REG_QUERY_R, 4, DLC_REG_QUERY_W, wq, 2, a, MB_TIMEOUT_QUERY)) return false;
  status = a[1] & 0xFF;                         // B3 = статус
  value  = a[2] >> 8;                           // B4 = значение (яркость/статус/цвет)
  return true;
}

bool Dlc02::rawDali(const RawReq& rq, uint8_t& status, uint8_t& hi, uint8_t& mi, uint8_t& lo) {
  if (++_serial == 0) _serial = 1;
  uint16_t w[6] = {
    (uint16_t)((0x12 << 8) | _serial),                    // B0=заголовок, B1=серийный
    (uint16_t)((rq.bus << 8) | rq.flags),                 // B2=шина, B3=флаги
    (uint16_t)((rq.mode << 8) | rq.hi),                   // B4=режим, B5=DATA_HI
    (uint16_t)((rq.mi << 8) | rq.lo),                     // B6=DATA_MI, B7=DATA_LO
    (uint16_t)((rq.dtr0 << 8) | rq.dtr1),                 // B8, B9 = DTR0, DTR1
    (uint16_t)((rq.dtr2 << 8) | rq.devType)               // B10=DTR2, B11=Device Type
  };
  uint16_t a[4];
  if (!_mb->readWriteRegs(DLC_REG_RAW_R, 4, DLC_REG_RAW_W, w, 6, a, MB_TIMEOUT_RAW)) return false;
  status = a[1] & 0xFF;
  hi = a[2] >> 8;
  mi = a[2] & 0xFF;
  lo = a[3] >> 8;
  return true;
}
