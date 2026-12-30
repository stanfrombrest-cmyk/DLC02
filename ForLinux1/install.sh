#!/bin/bash
# =============================================================
#  Установка DLC-02 Panel как systemd-сервиса (Proxmox LXC/VM, Debian/Ubuntu)
#  Запуск: sudo bash install.sh
# =============================================================
set -e

if [ "$(id -u)" -ne 0 ]; then
  echo "Запустите от root: sudo bash install.sh"
  exit 1
fi

install -m 0755 DLC02-Panel-linux-amd64 /usr/local/bin/dlc02-panel
mkdir -p /etc/dlc02-panel
[ -f /etc/dlc02-panel/dlc02pc.json ] || echo '{}' > /etc/dlc02-panel/dlc02pc.json
install -m 0644 dlc02-panel.service /etc/systemd/system/dlc02-panel.service
systemctl daemon-reload
systemctl enable --now dlc02-panel
sleep 1
systemctl --no-pager status dlc02-panel | head -8 || true

IP=$(hostname -I | awk '{print $1}')
echo
echo "=============================================================="
echo " Готово! Веб-панель:  http://${IP}:8080"
echo " Настройки в файле:   /etc/dlc02-panel/dlc02pc.json"
echo " Лог:                 journalctl -u dlc02-panel -f"
echo " Перезапуск:          systemctl restart dlc02-panel"
echo "=============================================================="
