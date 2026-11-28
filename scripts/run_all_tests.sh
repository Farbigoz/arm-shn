#!/bin/sh
# Сборка и прогон автотестов АРМ-ШН (без окон, QT_QPA_PLATFORM=offscreen).
#
#   scripts/run_all_tests.sh          # собрать build-tests и прогнать ctest
#
# В общий прогон не входят тесты, которым нужны внешние данные:
#   layout_test <конфиг> <конфиг_воспр>, recording_test <каталог>,
#   panel_test <каталог архива>, замеры r47_seekperf / v104_bench /
#   v104_transition (большие сгенерированные архивы) — запускаются вручную
#   из build-tests/tests/panel_test.
set -e
cd "$(dirname "$0")/.."
if [ ! -f build-tests/CMakeCache.txt ]; then
    cmake -S . -B build-tests -G Ninja -DCMAKE_BUILD_TYPE=Release \
          -DARM_SHN_BUILD_TESTS=ON
fi
cmake --build build-tests -j"$(nproc 2>/dev/null || echo 4)"
cd build-tests
QT_QPA_PLATFORM=offscreen ctest -j"$(nproc 2>/dev/null || echo 4)" --output-on-failure
