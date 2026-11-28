#!/bin/sh
# Сборка АРМ-ШН (Linux). Требуется: cmake, компилятор C++17, Qt5 или Qt6 dev.
set -e
cd "$(dirname "$0")/.."
cmake -B build -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build build -j"$(nproc 2>/dev/null || echo 4)"
echo
echo "Готово: build/arm_shn"
echo "Запуск: ./build/arm_shn config/peregon_novaya_makkaveevo.json"
