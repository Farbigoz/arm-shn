#!/bin/sh
# Обновление АРМ-ШН на целевом ПК: git pull → сборка → право на сырой
# сокет → перезапуск службы.
#
#   ~/arm-shn/scripts/update.sh            # обновить из GitHub и перезапустить
#   ~/arm-shn/scripts/update.sh --no-pull  # только пересобрать и перезапустить
#
# Право cap_net_raw (приём туннеля УТР, EtherType 0x892F) теряется при
# каждой пересборке бинарника — скрипт выдаёт его заново. sudo без пароля
# разрешён ровно для этой команды: /etc/sudoers.d/arm-shn
#   user ALL=(root) NOPASSWD: /usr/sbin/setcap cap_net_raw+ep /home/user/arm-shn/build/arm_shn
# Служба: deploy/arm_shn.service (её ExecStartPre тоже выдаёт право).
set -e
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
BIN="$ROOT/build/arm_shn"

if [ "$1" != "--no-pull" ]; then
    echo "== git pull"
    git pull --ff-only
fi

echo "== сборка"
if [ ! -f build/CMakeCache.txt ]; then
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
fi
cmake --build build --target arm_shn -j"$(nproc 2>/dev/null || echo 4)"

echo "== право на сырой сокет"
sudo -n /usr/sbin/setcap cap_net_raw+ep "$BIN"
getcap "$BIN"

if systemctl --user cat arm_shn.service >/dev/null 2>&1; then
    echo "== перезапуск службы arm_shn"
    systemctl --user restart arm_shn.service
    sleep 3
    systemctl --user --no-pager status arm_shn.service | head -5
else
    echo "Служба arm_shn не установлена: см. deploy/arm_shn.service"
fi
echo "Готово: $(git log --oneline -1)"
