# DLC-02 Panel для Linux — сервис в Proxmox (LXC)

Та же панель, что на Windows, но собрана в **статический Linux-бинарник** —
устанавливается одной командой и работает как сервис 24/7 рядом с Home Assistant.
Никаких зависимостей: не нужны ни Docker, ни Python, ни Node — только systemd
(есть в любом Debian/Ubuntu контейнере).

```
Proxmox ─┬─ VM: Home Assistant (+ Mosquitto broker, порт 1883)
         └─ LXC: dlc02-panel ──Modbus TCP :502──> DLC-02 ──DALI──> светильники
                     └────── MQTT autodiscovery ──────^
```

## Установка в Proxmox (10 минут)

**Шаг 1. Создайте LXC-контейнер** (Proxmox → Create CT):
- Template: **Debian 12**, unprivileged — галку можно оставить;
- 1 ядро, **512 МБ RAM**, 2 ГБ диска — с запасом;
- Сеть: DHCP или статический IP **в той же сети**, что DLC-02 и HA;
- Запустите контейнер.

**Шаг 2. Загрузите пакет в контейнер** (с ноутбука):

```bash
scp DLC02-Panel-Linux.zip root@IP_КОНТЕЙНЕРА:/tmp/
```

**Шаг 3. Установите** (в консоли контейнера):

```bash
apt update
apt install -y unzip
cd /tmp && unzip DLC02-Panel-Linux.zip
bash install.sh
```

Скрипт положит бинарник в `/usr/local/bin/dlc02-panel`, создаст сервис
`dlc02-panel` и включит автозапуск.

**Шаг 4. Настройте**: откройте `http://IP_КОНТЕЙНЕРА:8080` → Настройки:
- IP контроллера DLC-02 (кнопка «Найти DLC-02 в сети» работает и здесь);
- MQTT: IP сервера HA (аддон Mosquitto), порт 1883, логин/пароль → Сохранить;
- Сканирование шин → светильники появятся в HA.

## Управление сервисом

```bash
systemctl status dlc02-panel          # статус
journalctl -u dlc02-panel -f          # лог в реальном времени
systemctl restart dlc02-panel         # перезапуск после смены настроек сети
```

Конфиг: `/etc/dlc02-panel/dlc02pc.json` (обычно менять через веб-панель).

## Обновление версии

```bash
systemctl stop dlc02-panel
install -m 0755 DLC02-Panel-linux-amd64 /usr/local/bin/dlc02-panel
systemctl start dlc02-panel
```
(конфиг в `/etc/dlc02-panel/` сохраняется).

## Альтернативы

- **Docker** в VM — не нужен, LXC проще и легче;
- **VM вместо LXC** — можно, но лишние гигабайты;
- **Установить прямо в контейнер HA** — не рекомендуется (обновления HA
  затирают изменения), отдельный LXC надёжнее;
- **WT32-ETH01** — тот же мост можно портировать в прошивку платы, когда она
  приедет: тогда панель будет жить на отдельной железке, независимой от Proxmox.
