cmake_minimum_required(VERSION 3.16)
project(armshn_tests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core Gui Widgets Network)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets Network)

set(ARM_SHN_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../src)

# unimon (вендорная копия в third_party/unimon — «сабмодулем целиком»,
# как в главном CMakeLists): нужен для umrec_engine_test, который
# проверяет файлы АРМ-ШН библиотеками unimon::core/io (loadCaptureFile,
# MarkStore). Собираются только библиотеки unimon (UNIMON_TOP_LEVEL=OFF:
# приложение/тесты/утилиты unimon не собираются).
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/unimon
                 ${CMAKE_CURRENT_BINARY_DIR}/third_party/unimon)

# v1.0.6: mp709 (USB-реле) — нужен mp709_relay_test. Как в главном
# CMakeLists: STATIC_LIBUSB=ON + link_directories для окружений,
# где libusb доступна только статически (.a + libudev)
link_directories("$ENV{QTROOT}/usr/lib/x86_64-linux-gnu")
set(STATIC_LIBUSB ON)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/mp709
                 ${CMAKE_CURRENT_BINARY_DIR}/third_party/mp709
                 EXCLUDE_FROM_ALL)

# Тест панели «Воспроизведение архива»: ползунок, автопереход на следующий
# файл, полный выход в оперативный режим по концу архива.
add_executable(r38_probe
    test_r38_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r38_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r38_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(r40_probe
    test_r40_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r40_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r40_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(p4_diag
    test_p4_diag.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(p4_diag PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(p4_diag PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(r47_seekperf
    test_r47_seekperf.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r47_seekperf PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r47_seekperf PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r49_perf
    test_r49_perf.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r49_perf PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r49_perf PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)





add_executable(r54_probe
    test_r54_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r54_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r54_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r54_hang
    test_r54_hang.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r54_hang PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r54_hang PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# v1.0.4: замер зависаний на БОЛЬШИХ файлах архива (300+ МБ):
# открытие .utrar/.umrec, переход по ползунку — модель замечания
# оператора. Критерий: каждая операция ≤ 300 мс (GUI не «виснет»).
add_executable(v104_bench
    test_v104_bench.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(v104_bench PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(v104_bench PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# v1.0.6: USB-реле MP709 — сигнализация ошибок (мок-режим)
add_executable(mp709_relay_test
    test_mp709_relay.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/RelayController.h
    ${ARM_SHN_SRC_DIR}/RelayController.cpp
    ${ARM_SHN_SRC_DIR}/FiberDiag.h
    ${ARM_SHN_SRC_DIR}/FiberDiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(mp709_relay_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(mp709_relay_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
    mp709::mp709
)

# v1.0.5: П2/П4 — перемотка .umrec без мигания/журнала, графики
add_executable(v105_umrec_ux
    test_v105_umrec_ux.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(v105_umrec_ux PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(v105_umrec_ux PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# v1.0.4: автопереход между файлами при асинхронном открытии
# (panel_test показал: первый файл доигрывается, второй — нет)
add_executable(v104_transition
    test_v104_transition.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/ToolbarIcons.h
)
target_include_directories(v104_transition PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(v104_transition PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r55_probe
    test_r55_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r55_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r55_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r56_probe
    test_r56_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r56_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r56_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r57_measure
    test_r57_measure.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r57_measure PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r57_measure PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r57_probe
    test_r57_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r57_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r57_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r56_diag
    test_r56_diag.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r56_diag PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r56_diag PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r55_diag
    test_r55_diag.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r55_diag PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r55_diag PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r53_probe
    test_r53_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r53_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r53_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r52_probe
    test_r52_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r52_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r52_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r51_probe
    test_r51_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r51_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r51_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r50_probe
    test_r50_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r50_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r50_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r49_probe
    test_r49_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r49_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r49_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r48_probe
    test_r48_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r48_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r48_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r47_probe
    test_r47_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r47_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r47_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

add_executable(r46_probe
    test_r46_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r46_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r46_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(r45_probe
    test_r45_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r45_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r45_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(r44_probe
    test_r44_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r44_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r44_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(p3_diag
    test_p3_diag.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(p3_diag PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(p3_diag PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(r41_probe
    test_r41_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r41_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r41_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(r39_probe
    test_r39_probe.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r39_probe PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r39_probe PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
add_executable(panel_test
    test_panel.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(panel_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(panel_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(panel_test PRIVATE -Wall -Wextra)
endif()

# Автотест кнопки «Перейти» (п.4): переход к заданному времени открывает
# нужный часовой файл архива (другой файл, «дыра», до/после архива,
# прыжок без открытого файла).
add_executable(jump_test
    test_jump.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(jump_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(jump_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(jump_test PRIVATE -Wall -Wextra)
endif()

# Визуальный тест окна «График канала УТР» (снимки в PNG).
add_executable(channel_graph_test
    test_channel_graph.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/ChannelGraph.h
    ${ARM_SHN_SRC_DIR}/ChannelGraph.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(channel_graph_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(channel_graph_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Автотест смены показателя графика канала (п.6): выбор показателя
# меняет график и не сбрасывается; сохраняется при смене канала.
add_executable(indicator_test
    test_indicator.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/ChannelGraph.h
    ${ARM_SHN_SRC_DIR}/ChannelGraph.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(indicator_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(indicator_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Автотест непрерывной записи при воспроизведении (п.3).
add_executable(recording_test
    test_recording.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(recording_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(recording_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Автотест TTL-контроля живых данных: механизм magenta («НЕТ ДАННЫХ»),
# восстановление связи и коалесценция сигналов utrChanged.
add_executable(ttl_test
    test_ttl.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(ttl_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(ttl_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(ttl_test PRIVATE -Wall -Wextra)
endif()

# Автотест сохранения/восстановления компоновки и кнопок-переключателей (п.1)
add_executable(layout_test
    test_layout.cpp
    ${ARM_SHN_SRC_DIR}/MainWindow.h
    ${ARM_SHN_SRC_DIR}/MainWindow.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.h
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.cpp
    ${ARM_SHN_SRC_DIR}/JournalLog.h
    ${ARM_SHN_SRC_DIR}/JournalLog.cpp
    ${ARM_SHN_SRC_DIR}/AppConfig.h
    ${ARM_SHN_SRC_DIR}/AppConfig.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/ToolbarIcons.h
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/DetailsPanel.h
    ${ARM_SHN_SRC_DIR}/DetailsPanel.cpp
    ${ARM_SHN_SRC_DIR}/LegendWindow.h
    ${ARM_SHN_SRC_DIR}/LegendWindow.cpp
    ${ARM_SHN_SRC_DIR}/ChannelGraph.h
    ${ARM_SHN_SRC_DIR}/ChannelGraph.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_compile_definitions(layout_test PRIVATE
    ARM_SHN_DEFAULT_CONFIG_DIR="${ARM_SHN_SRC_DIR}/../config")
target_include_directories(layout_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(layout_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Снимок окна «Легенда обозначений мнемосхемы» (проверка читаемости).
add_executable(legend_shot
    test_legend.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/LegendWindow.h
    ${ARM_SHN_SRC_DIR}/LegendWindow.cpp
)
target_include_directories(legend_shot PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(legend_shot PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Геометрия мнемосхемы (регрессия «легенда недостижима при увеличении»):
# легенда внутри sceneRect при любой раскладке (змейка / 1 / 3 ряда /
# скрыть подключение) + крупный снимок УТР (батарея у ПИТ ±24 В).
add_executable(scheme_geom_test
    test_scheme_geom.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(scheme_geom_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(scheme_geom_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(scheme_geom_test PRIVATE -Wall -Wextra)
endif()

# Автотест сохранения вида мнемосхемы (масштаб) между сеансами.
add_executable(viewstate_test
    test_viewstate.cpp
    ${ARM_SHN_SRC_DIR}/MainWindow.h
    ${ARM_SHN_SRC_DIR}/MainWindow.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.h
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.cpp
    ${ARM_SHN_SRC_DIR}/JournalLog.h
    ${ARM_SHN_SRC_DIR}/JournalLog.cpp
    ${ARM_SHN_SRC_DIR}/AppConfig.h
    ${ARM_SHN_SRC_DIR}/AppConfig.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/ToolbarIcons.h
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/DetailsPanel.h
    ${ARM_SHN_SRC_DIR}/DetailsPanel.cpp
    ${ARM_SHN_SRC_DIR}/LegendWindow.h
    ${ARM_SHN_SRC_DIR}/LegendWindow.cpp
    ${ARM_SHN_SRC_DIR}/ChannelGraph.h
    ${ARM_SHN_SRC_DIR}/ChannelGraph.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_compile_definitions(viewstate_test PRIVATE
    ARM_SHN_DEFAULT_CONFIG_DIR="${ARM_SHN_SRC_DIR}/../config")
target_include_directories(viewstate_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(viewstate_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Автотесты 7-го замечания: меню «Диагностика», единый конфиг со
# встроенной схемой, рефакторинг парсера телеметрии.
add_executable(menu_test
    test_menu.cpp
    ${ARM_SHN_SRC_DIR}/MainWindow.h
    ${ARM_SHN_SRC_DIR}/MainWindow.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.h
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.cpp
    ${ARM_SHN_SRC_DIR}/JournalLog.h
    ${ARM_SHN_SRC_DIR}/JournalLog.cpp
    ${ARM_SHN_SRC_DIR}/AppConfig.h
    ${ARM_SHN_SRC_DIR}/AppConfig.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/ToolbarIcons.h
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/DetailsPanel.h
    ${ARM_SHN_SRC_DIR}/DetailsPanel.cpp
    ${ARM_SHN_SRC_DIR}/LegendWindow.h
    ${ARM_SHN_SRC_DIR}/LegendWindow.cpp
    ${ARM_SHN_SRC_DIR}/ChannelGraph.h
    ${ARM_SHN_SRC_DIR}/ChannelGraph.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_compile_definitions(menu_test PRIVATE
    ARM_SHN_DEFAULT_CONFIG_DIR="${ARM_SHN_SRC_DIR}/../config")
target_include_directories(menu_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(menu_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(menu_test PRIVATE -Wall -Wextra)
endif()

# Автотесты 8-го раунда: FSFB/2 (парсер, IP-ключ эндпоинта, монитор по
# UDP, панель диагностики УТР с обменами FSFB/2, единый конфиг на лету)
# и дополнение по записи реального трафика: туннель УТР (0x892F),
# приём телеметрии из сырых кадров, чтение pcapng.
add_executable(pb_reset_test
    test_playback_reset.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(pb_reset_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(pb_reset_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(pb_reset_test PRIVATE -Wall -Wextra)
endif()

# Автотест ЯКОРЯ НАЧАЛА ВОСПРОИЗВЕДЕНИЯ (замечание оператора: при
# переключении на другой файл архива все модули «теряли связь» — magenta
# до ближайшего снимка с данными; у файлов с пустым началом — десятки
# секунд). Открытие переносит позицию к первым данным файла.
add_executable(pb_anchor_test
    test_pb_anchor.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(pb_anchor_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(pb_anchor_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(pb_anchor_test PRIVATE -Wall -Wextra)
endif()

# Автотест БЕСШОВНОГО ПЕРЕКЛЮЧЕНИЯ файлов архива (замечание оператора:
# при переключении на другой файл журнал пишет «Выход в оперативный
# режим» и дюжину «связь восстановлена (архив)»). Проверяется: переключение
# без сигнала stopped (режим не прерывается), с сигналом fileSwitched;
# без «восстановлена»-спама; сохранность журналирования реальных
# переходов (потеря по TTL / возврат); честный возврат в оперативный
# режим при неудачном переключении и при настоящем закрытии.
add_executable(pb_switch_test
    test_pb_switch.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(pb_switch_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(pb_switch_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(pb_switch_test PRIVATE -Wall -Wextra)
endif()

# Автотест журнала событий в файлах «один день — один файл» (JournalLog):
# дописывание, чтение дня, последние N записей по всем дням, смена каталога.
add_executable(journal_test
    test_journal.cpp
    ${ARM_SHN_SRC_DIR}/JournalLog.h
    ${ARM_SHN_SRC_DIR}/JournalLog.cpp
)
target_include_directories(journal_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(journal_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
)
if (NOT MSVC)
    target_compile_options(journal_test PRIVATE -Wall -Wextra)
endif()

# Автотест ДВОИЧНОЙ телеметрии udiag v2 (прошивка УТР v1.0.3):
# парсер схемы из частей, записи каналов/логики по схеме, метки времени,
# приём из туннеля УТР (0x892F) и обычным сокетом, соседство текстового
# протокола v1.0.x, применение в AppState (сбросы синхронизации/WD/lock),
# архив v2 (новые поля блока УТР).
add_executable(udiag_test
    test_udiag.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/RawEth.h
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(udiag_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(udiag_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
if (NOT MSVC)
    target_compile_options(udiag_test PRIVATE -Wall -Wextra)
endif()

# Автотест реле Н/Ж «Схема смены направления» (Раунд 33; переименована в Раунде 36)
# (Ok под током / Muted обесточено) без снимков — SchemeView.cpp
# компилируется в ту же единицу трансляции для доступа к m_relayLamps.
add_executable(relay_test
    test_relay.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/DetailsPanel.h
    ${ARM_SHN_SRC_DIR}/DetailsPanel.cpp
    ${ARM_SHN_SRC_DIR}/ChannelGraph.h
    ${ARM_SHN_SRC_DIR}/ChannelGraph.cpp
    ${ARM_SHN_SRC_DIR}/LegendWindow.h
    ${ARM_SHN_SRC_DIR}/LegendWindow.cpp
    ${ARM_SHN_SRC_DIR}/JournalLog.h
    ${ARM_SHN_SRC_DIR}/JournalLog.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/RawEth.h
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp

    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(relay_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(relay_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Автотест .umrec (Раунд 34): формат unimon. ЭТАЛОННЫЙ recorder unimon
# (src/io/recorder.cpp v1.0.2) компилируется в тест — проверка ДВУСТОРОННЕЙ
# совместимости: файлы АРМ-ШН читаются RecordReader unimon, захваты
# unimon — UmrecReader АРМ-ШН. Собирается только при наличии эталонных
# файлов unimon_ref (они лежат вне поставляемого архива).
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unimon_ref/io/recorder.cpp")
add_executable(umrec_test
    test_umrec.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${CMAKE_CURRENT_SOURCE_DIR}/unimon_ref/io/recorder.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/unimon_ref/core/timebase.cpp
)
target_include_directories(umrec_test PRIVATE
    ${ARM_SHN_SRC_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/unimon_ref
)
target_link_libraries(umrec_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Network
)
endif()

# Автотест воспроизведения .umrec (Раунд 34): PlaybackDriver открывает
# захват unimon, прогон датаграмм через UdpTelemetry::feedMessage,
# перенос в отображение (applyLiveAsArchived). Синтетика + реальный
# файл e2e-прогона (если записан).
add_executable(umrec_pb_test
    test_umrec_pb.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(umrec_pb_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(umrec_pb_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Автотест меток захвата .umrec (unimon v1.0.2, docs/library.md
# «Метки в архиве»): UmrecMarkStore — порт MarkStore unimon.
#  1) round-trip save/load: авторы user/agent/HOST, точка/интервал,
#     note, nextId, сортировка, дубли/мусор id пропускаются;
#  2) markFileFor: <архив>.umrec.marks.json рядом с файлом часа;
#  3) интеграция: AppState ставит host-метку «перезапуск УТР» при
#     скачке наработки назад, файл меток пишется рядом с файлом часа.
add_executable(umrec_marks_test
    test_umrec_marks.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/TelemetryTypes.h
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(umrec_marks_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(umrec_marks_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Автотест интеграции с unimon::engine (Раунд 35): unimon подключён
# вендорной копией в third_party/unimon («сабмодулем целиком»,
# docs/library.md «Подключение»). Проверки на УРОВНЕ БИБЛИОТЕК unimon:
#  1) loadCaptureFile() (unimon::io) читает файл UmrecWriter АРМ-ШН:
#     реестр (устройства/группы/сигналы), schemaBound, CaptureFileInfo;
#  2) MarkStore (unimon::core) читает .marks.json UmrecMarks АРМ-ШН:
#     автор «host» распознаётся (взаимная совместимость v1.0.2).
# Линкуется с настоящими unimon::core/unimon::io из third_party.
add_executable(umrec_engine_test
    test_umrec_engine.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
)
target_include_directories(umrec_engine_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(umrec_engine_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Network
    unimon::core
    unimon::io
)

# Снимки Раунда 35 (визуальная проверка): окно в живом режиме с включённой
# записью (захват .umrec + файл меток) и журнал архива при воспроизведении
# .umrec (сводка меток + note). В песочнице — как отдельная цель.
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../../scripts/r35_visual_check.cpp")
add_executable(r35_visual_check
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../scripts/r35_visual_check.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/DetailsPanel.h
    ${ARM_SHN_SRC_DIR}/DetailsPanel.cpp
    ${ARM_SHN_SRC_DIR}/LegendWindow.h
    ${ARM_SHN_SRC_DIR}/LegendWindow.cpp
    ${ARM_SHN_SRC_DIR}/ChannelGraph.h
    ${ARM_SHN_SRC_DIR}/ChannelGraph.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/MainWindow.h
    ${ARM_SHN_SRC_DIR}/MainWindow.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.h
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.cpp
    ${ARM_SHN_SRC_DIR}/AppConfig.h
    ${ARM_SHN_SRC_DIR}/AppConfig.cpp
    ${ARM_SHN_SRC_DIR}/JournalLog.h
    ${ARM_SHN_SRC_DIR}/JournalLog.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(r35_visual_check PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r35_visual_check PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
endif()

# Автотест Раунда 36 (замечания оператора): единый блок «Схема смены
# направления» с реле Н/Ж, подписи блоков не обрезаются (перенос по
# словам), вид «Схема с подключениями» (миниатюрные УТР с портами ВОЛС
# и состоянием), выборка файлов архива по промежутку для копирования
# на USB-накопитель.
add_executable(round36_test
    test_round36.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.h
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/AppConfig.h
    ${ARM_SHN_SRC_DIR}/AppConfig.cpp
    ${ARM_SHN_SRC_DIR}/JournalLog.h
    ${ARM_SHN_SRC_DIR}/JournalLog.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
)
target_include_directories(round36_test PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(round36_test PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Снимки Раунда 36 (визуальная проверка): мнемосхема с единым блоком
# «Схема смены направления» и полными названиями блоков; вид «Схема с
# подключениями» (миниатюрные УТР с портами ВОЛС и состоянием);
# диалог копирования архива на USB-накопитель + само копирование.
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../../scripts/r36_visual_check.cpp")
add_executable(r36_visual_check
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../scripts/r36_visual_check.cpp
    ${ARM_SHN_SRC_DIR}/AppState.h
    ${ARM_SHN_SRC_DIR}/AppState.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.h
    ${ARM_SHN_SRC_DIR}/PlaybackDriver.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.h
    ${ARM_SHN_SRC_DIR}/ArchiveWriter.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveReader.h
    ${ARM_SHN_SRC_DIR}/ArchiveReader.cpp
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.h
    ${ARM_SHN_SRC_DIR}/ArchiveCopyDialog.cpp
    ${ARM_SHN_SRC_DIR}/SchemeConfig.h
    ${ARM_SHN_SRC_DIR}/SchemeConfig.cpp
    ${ARM_SHN_SRC_DIR}/SchemeView.h
    ${ARM_SHN_SRC_DIR}/SchemeView.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.h
    ${ARM_SHN_SRC_DIR}/UtrMiniItem.cpp
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.h
    ${ARM_SHN_SRC_DIR}/UdpTelemetry.cpp
    ${ARM_SHN_SRC_DIR}/Udiag.h
    ${ARM_SHN_SRC_DIR}/Udiag.cpp
    ${ARM_SHN_SRC_DIR}/Umrec.h
    ${ARM_SHN_SRC_DIR}/Umrec.cpp
    ${ARM_SHN_SRC_DIR}/UmrecMarks.h
    ${ARM_SHN_SRC_DIR}/UmrecMarks.cpp
    ${ARM_SHN_SRC_DIR}/UtrItem.cpp
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.h
    ${ARM_SHN_SRC_DIR}/PlaybackPanel.cpp
    ${ARM_SHN_SRC_DIR}/AppConfig.h
    ${ARM_SHN_SRC_DIR}/AppConfig.cpp
    ${ARM_SHN_SRC_DIR}/JournalLog.h
    ${ARM_SHN_SRC_DIR}/JournalLog.cpp
    ${ARM_SHN_SRC_DIR}/Theme.h
    ${ARM_SHN_SRC_DIR}/ToolbarIcons.h
    ${ARM_SHN_SRC_DIR}/UtrItem.h
    ${ARM_SHN_SRC_DIR}/DetailsPanel.h
    ${ARM_SHN_SRC_DIR}/DetailsPanel.cpp
    ${ARM_SHN_SRC_DIR}/ChannelGraph.h
    ${ARM_SHN_SRC_DIR}/ChannelGraph.cpp
    ${ARM_SHN_SRC_DIR}/LegendWindow.h
    ${ARM_SHN_SRC_DIR}/LegendWindow.cpp
    ${ARM_SHN_SRC_DIR}/MainWindow.h
    ${ARM_SHN_SRC_DIR}/MainWindow.cpp
)
target_include_directories(r36_visual_check PRIVATE ${ARM_SHN_SRC_DIR})
target_link_libraries(r36_visual_check PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)
endif()
