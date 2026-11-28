cmake_minimum_required(VERSION 3.16)

project(arm_shn
    VERSION 1.3.0
    DESCRIPTION "АРМ-ШН: рабочее место электромеханика СЦБ для мониторинга устройств УТР на перегоне с ЧКАБ"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# --- Qt 6 или Qt 5 (общее подмножество) -------------------------------------
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core Gui Widgets Network)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets Network)

message(STATUS "АРМ-ШН: используется Qt ${QT_VERSION_MAJOR} "
               "(${Qt${QT_VERSION_MAJOR}_VERSION})")

# --- unimon как vendored-«сабмодуль» (unimon v1.0.2) -------------------------
# Подключается целиком копией в third_party/unimon (git submodule
# add <url> third_party/unimon, здесь — распаковка unimon_v.1.0.2.zip:
# «unimon подключается сабмодулем целиком», docs/library.md).
# Собираются ТОЛЬКО библиотеки unimon::proto/core/io/engine (приложение,
# тесты и утилиты выключены: UNIMON_BUILD_*=OFF при подключении чужим
# проектом), глобальные настройки хоста не трогаются (CMAKE_CXX_STANDARD
# и пр. заданы выше и не переопределяются).
# Форматы общие с АРМ-ШН: .umrec-захват (UmrecWriter/UmrecReader — порт
# recorder) и метки захвата .marks.json (UmrecMarks — порт MarkStore);
# сами библиотеки engine АРМ-ШН пока не использует: разбор udiag свой
# (Udiag.cpp) с отображением состояния УТР на мнемосхеме перегона.
add_subdirectory(third_party/unimon)

# --- mp709: USB-реле MP709 (vendored-копия проекта mp709.zip) ----------------
# v1.0.6: реле сигнализации ошибок телеметрии (УТР пропал из сети /
# нет связи в порту ВОЛС). Библиотека mp709::mp709 поверх libusb-1.0
# (HID feature reports). Приложение и установка выключены — нужна
# только статическая библиотека; udev-правило для доступа без root:
# third_party/mp709/99-mp709.rules (см. README mp709).
# STATIC_LIBUSB=ON: окружения с libusb только в виде .a требуют
# явной линковки libudev (см. third_party/mp709/CMakeLists.txt).
# link_directories до add_subdirectory: -ludev из mp709 должен
# находиться в окружениях «deb-пакеты в префиксе» (QTROOT)
link_directories("$ENV{QTROOT}/usr/lib/x86_64-linux-gnu")
set(STATIC_LIBUSB ON)
add_subdirectory(third_party/mp709 EXCLUDE_FROM_ALL)

set(ARM_SHN_SOURCES
    src/main.cpp
    src/Version.h
    src/Theme.h
    src/TelemetryTypes.h
    src/RelayController.h
    src/RelayController.cpp
    src/FiberDiag.h
    src/FiberDiag.cpp
    src/RawEth.h
    src/SchemeConfig.h
    src/SchemeConfig.cpp
    src/AppConfig.h
    src/AppConfig.cpp
    src/JournalLog.h
    src/JournalLog.cpp
    src/UdpTelemetry.h
    src/UdpTelemetry.cpp
    src/Udiag.h
    src/Udiag.cpp
    src/Umrec.h
    src/Umrec.cpp
    src/UmrecMarks.h
    src/UmrecMarks.cpp
    src/ArchiveWriter.h
    src/ArchiveWriter.cpp
    src/ArchiveRecorder.h
    src/ArchiveRecorder.cpp
    src/ArchiveReader.h
    src/ArchiveReader.cpp
    src/AppState.h
    src/AppState.cpp
    src/PlaybackDriver.h
    src/PlaybackDriver.cpp
    src/UtrItem.h
    src/UtrItem.cpp
    src/UtrMiniItem.cpp
    src/UtrMiniItem.h
    src/SchemeView.h
    src/SchemeView.cpp
    src/ArchiveCopyDialog.h
    src/ArchiveCopyDialog.cpp

    src/DetailsPanel.h
    src/DetailsPanel.cpp
    src/LegendWindow.h
    src/LegendWindow.cpp
    src/ChannelGraph.h
    src/ChannelGraph.cpp
    src/ToolbarIcons.h
    src/PlaybackPanel.h
    src/PlaybackPanel.cpp
    src/MainWindow.h
    src/MainWindow.cpp
)

add_executable(arm_shn WIN32
    ${ARM_SHN_SOURCES}
)

# Версия в программе: arm_shn_version.h (версия + коммит git) обновляется
# при каждой сборке — в заголовке окна и журнале видно, что собрано
set(ARM_SHN_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_target(arm_shn_version
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
            -DOUT=${ARM_SHN_GEN_DIR}/arm_shn_version.h
            -DVERSION=${PROJECT_VERSION}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.cmake
    BYPRODUCTS ${ARM_SHN_GEN_DIR}/arm_shn_version.h
    COMMENT "Версия АРМ-ШН"
    VERBATIM)
add_dependencies(arm_shn arm_shn_version)
target_include_directories(arm_shn PRIVATE ${ARM_SHN_GEN_DIR})

target_link_libraries(arm_shn PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
    mp709::mp709          # USB-реле MP709 (third_party/mp709, libusb)
    unimon::io            # архив в формате unimon (UMREC2, папка частей)
)


if (MSVC)
    target_compile_options(arm_shn PRIVATE /utf-8 /W3)
else()
    target_compile_options(arm_shn PRIVATE -Wall -Wextra)
endif()

# Путь к каталогу конфигурации по умолчанию (для запуска из дерева сборки)
if (NOT DEFINED ARM_SHN_DEFAULT_CONFIG_DIR)
    set(ARM_SHN_DEFAULT_CONFIG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/config")
endif()
target_compile_definitions(arm_shn PRIVATE
    ARM_SHN_DEFAULT_CONFIG_DIR="${ARM_SHN_DEFAULT_CONFIG_DIR}")

# --- Автотесты (по умолчанию выключены) ------------------------------------
option(ARM_SHN_BUILD_TESTS "Собирать автотесты tests/panel_test" OFF)
if (ARM_SHN_BUILD_TESTS)
    set(ARM_SHN_CORE_SOURCES ${ARM_SHN_SOURCES})
    list(REMOVE_ITEM ARM_SHN_CORE_SOURCES src/main.cpp)
    add_library(armshn_core STATIC ${ARM_SHN_CORE_SOURCES})
    target_include_directories(armshn_core PUBLIC src ${ARM_SHN_GEN_DIR})
    target_link_libraries(armshn_core PUBLIC
        Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Gui
        Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Network
        mp709::mp709 unimon::io)
    target_compile_definitions(armshn_core PUBLIC
        ARM_SHN_DEFAULT_CONFIG_DIR="${ARM_SHN_DEFAULT_CONFIG_DIR}")
    add_dependencies(armshn_core arm_shn_version)
    enable_testing()
    add_subdirectory(tests/panel_test)
endif()

# Проверка чтения файлов архива (UMREC1/UMREC2) кодом воспроизведения АРМ-ШН:
#   cmake --build build --target umrec_check && build/umrec_check <файл.umrec>
add_executable(umrec_check EXCLUDE_FROM_ALL
    tools/umrec_check/umrec_check.cpp src/Umrec.cpp)
target_include_directories(umrec_check PRIVATE src)
target_link_libraries(umrec_check PRIVATE Qt${QT_VERSION_MAJOR}::Core unimon::io)

install(TARGETS arm_shn
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION bin
)
install(DIRECTORY config/ DESTINATION share/arm-shn/config)
