#pragma once
// =========================================================================
//  Конфигурация железа и параметров связи
// =========================================================================

// ---- Ethernet на WT32-ETH01 (чип LAN8720 на плате) ----
// Обёрнуто в #ifndef: сборочная среда wt32-eth01 сама задаёт ETH_PHY_POWER и др.,
// чтобы не было предупреждений "macro redefined".
#ifndef ETH_PHY_TYPE
#define ETH_PHY_TYPE  ETH_PHY_LAN8720
#endif
#ifndef ETH_PHY_ADDR
#define ETH_PHY_ADDR  1                    // адрес PHY на WT32-ETH01
#endif
#ifndef ETH_PHY_POWER
#define ETH_PHY_POWER (-1)                 // вывода управления питанием нет
#endif
#ifndef ETH_PHY_MDC
#define ETH_PHY_MDC   23                   // тактирование PHY
#endif
#ifndef ETH_PHY_MDIO
#define ETH_PHY_MDIO  18                   // данные PHY
#endif
#ifndef ETH_CLK_MODE
#define ETH_CLK_MODE  ETH_CLOCK_GPIO0_IN   // 50 МГц приходит на GPIO0
#endif

// ---- Аварийный IP панели, если DHCP недоступен ----
#define PANEL_FALLBACK_IP   "192.168.1.99"
#define PANEL_FALLBACK_GW   "192.168.1.1"
#define PANEL_FALLBACK_MASK "255.255.255.0"

// ---- DLC-02 по умолчанию (как в вашем Modbus Poll: 192.168.1.25:502, ID 255) ----
#define DLC_DEF_IP   "192.168.1.25"
#define DLC_DEF_PORT 502
#define DLC_DEF_UNIT 0xFF                  // мануал: Unit Identifier фиксирован 0xFF

// ---- Ограничения Modbus DLC-02 (мануал, разд. 5.1) ----
#define MB_MIN_PERIOD_MS 110               // min request period 100 мс + запас
#define MB_BACKOFF_MS    5000              // пауза опроса после неудачи связи
#define MB_TIMEOUT_RELAY 400               // FC03 реле (ответ ~20 мс)
#define MB_TIMEOUT_CTRL  800               // FC10 команды 41001/43001
#define MB_TIMEOUT_QUERY 1200              // FC17 запрос 42001 (ждём DALI-ответ)
#define MB_TIMEOUT_RAW   1500              // FC17 прозрачная передача 40001

// ---- Циклы опроса ----
#define DEF_POLL_MS       1000             // опрос реле
#define LAMP_POLL_MS      400              // опрос яркости: один светильник за цикл
