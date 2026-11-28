#!/bin/sh
# Обновление АРМ-ШН на целевом ПК:
#   git pull → сборка → автотесты → право на сырой сокет → перезапуск
#   службы → проверка, что служба поднялась (иначе откат на прежний бинарник).
#
#   ~/arm-shn/scripts/update.sh              # обновить из GitHub
#   ~/arm-shn/scripts/update.sh --no-pull    # пересобрать текущее
#   ~/arm-shn/scripts/update.sh --no-tests   # без автотестов (срочно)
#
# Рабочий конфиг объекта — ВНЕ репозитория: ~/.config/arm-shn/arm-shn.json.
# При первом запуске он создаётся копией config/arm-shn.json (образец);
# дальше правится только на месте и git pull не мешает.
#
# Право cap_net_raw (приём туннеля УТР, EtherType 0x892F) теряется при
# каждой пересборке бинарника — скрипт выдаёт его заново. sudo без пароля
# разрешён ровно для этой команды: /etc/sudoers.d/arm-shn
#   user ALL=(root) NOPASSWD: /usr/sbin/setcap cap_net_raw+ep /home/user/arm-shn/build/arm_shn
set -eu
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
BIN="$ROOT/build/arm_shn"
PREV="$ROOT/build/arm_shn.prev"
SITE_DIR="$HOME/.config/arm-shn"
SITE_CFG="$SITE_DIR/arm-shn.json"
UNIT_SRC="$ROOT/deploy/arm_shn.service"
UNIT_DST="$HOME/.config/systemd/user/arm_shn.service"
JOBS="$(nproc 2>/dev/null || echo 4)"

PULL=1
TESTS=1
for a in "$@"; do
    case "$a" in
        --no-pull)  PULL=0 ;;
        --no-tests) TESTS=0 ;;
        *) echo "Неизвестный параметр: $a" >&2; exit 2 ;;
    esac
done

fail() { echo "ОШИБКА: $*" >&2; exit 1; }

restore_prev() {
    if [ -f "$PREV" ]; then
        cp -p "$PREV" "$BIN"
        sudo -n /usr/sbin/setcap cap_net_raw+ep "$BIN" || true
        echo "Восстановлен прежний бинарник"
    fi
}

if [ "$PULL" = 1 ]; then
    echo "== git pull"
    git pull --ff-only || fail "git pull не прошёл (локальные изменения в ~/arm-shn?): git status"
fi

echo "== конфиг объекта: $SITE_CFG"
if [ ! -f "$SITE_CFG" ]; then
    mkdir -p "$SITE_DIR"
    cp "$ROOT/config/arm-shn.json" "$SITE_CFG"
    echo "Создан из образца config/arm-shn.json — дальше правьте его, а не образец"
fi

echo "== сборка"
# Рабочий бинарник — в запас (откат при провале тестов или запуска)
if [ -f "$BIN" ]; then
    cp -p "$BIN" "$PREV"
fi
if [ ! -f build/CMakeCache.txt ]; then
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
fi
cmake --build build --target arm_shn -j"$JOBS" || fail "сборка не прошла — служба не тронута"

if [ "$TESTS" = 1 ]; then
    echo "== автотесты"
    if ! "$ROOT/scripts/run_all_tests.sh"; then
        restore_prev
        fail "автотесты не прошли — служба не перезапущена, бинарник прежний"
    fi
fi

echo "== право на сырой сокет"
sudo -n /usr/sbin/setcap cap_net_raw+ep "$BIN"
getcap "$BIN"

echo "== служба arm_shn"
mkdir -p "$(dirname "$UNIT_DST")"
if ! cmp -s "$UNIT_SRC" "$UNIT_DST" 2>/dev/null; then
    cp "$UNIT_SRC" "$UNIT_DST"
    systemctl --user daemon-reload
    systemctl --user enable arm_shn.service >/dev/null 2>&1 || true
    echo "Файл службы обновлён из deploy/arm_shn.service"
fi

restarts() { systemctl --user show arm_shn.service -p NRestarts --value 2>/dev/null || echo 0; }

systemctl --user restart arm_shn.service
R0="$(restarts)"
PID0="$(systemctl --user show arm_shn.service -p MainPID --value)"
echo "Проверка запуска (15 с)…"
sleep 15
ACTIVE="$(systemctl --user is-active arm_shn.service || true)"
R1="$(restarts)"
PID1="$(systemctl --user show arm_shn.service -p MainPID --value)"
if [ "$ACTIVE" != "active" ] || [ "$R1" != "$R0" ] || [ "$PID1" != "$PID0" ]; then
    echo "Служба не поднялась (состояние $ACTIVE, перезапусков $R0 → $R1)" >&2
    journalctl --user -u arm_shn.service -n 20 --no-pager >&2 || true
    restore_prev
    systemctl --user restart arm_shn.service
    fail "новая версия не запустилась — откат на прежний бинарник"
fi
systemctl --user --no-pager status arm_shn.service | head -5
echo "Готово: $(git log --oneline -1)"
