# mp709

Управление USB-реле [MP709](http://masterkit.ru/shop/smarthome/executive-devices/1320248) (Masterkit, VID `16c0`, PID `05df`) под Windows и Linux.

В проекте две независимые реализации одного протокола (HID feature report'ы через control endpoint):

| Компонент | Язык | Платформы | Зависимости |
|---|---|---|---|
| `mp709.py` | Python 3 | Windows, Linux | пакет `hidapi` |
| `cpp/` | C++17 | Linux, WSL | `libusb-1.0`, CMake |

Дополнительно:

- `99-mp709.rules` — udev-правило для доступа к реле без root на Linux;
- `mp709.py.orig` — исходная версия скрипта на pyusb 0.4, оставлена для истории (не работает на современных системах).

---

## Python: mp709.py

### Установка

```bash
pip install hidapi
```

На Linux дополнительно нужны заголовки libusb и права доступа (см. раздел «Linux: права доступа»):

```bash
sudo apt install python3-pip gcc libusb-1.0-0-dev python3-dev
pip install hidapi
```

### Использование

```bash
python mp709.py -v                 # информация: family, fw, id, состояние
python mp709.py --state on         # включить
python mp709.py --state off        # выключить
python mp709.py --state toggle     # переключить
python mp709.py --state noChange   # только прочитать состояние (по умолчанию)
python mp709.py --id 4399 -v       # работать только с реле с hardware id 4399
```

`--id 0` (по умолчанию) — управлять всеми найденными реле.

---

## C++: библиотека и консольная утилита (каталог `cpp/`)

Два CMake-таргета:

- `mp709` (алиас `mp709::mp709`) — библиотека, статическая по умолчанию (`-DBUILD_SHARED_LIBS=ON` для shared);
- `mp709-cli` — терминальное приложение для прямого управления реле.

### Сборка

```bash
sudo apt install g++ cmake pkg-config libusb-1.0-0-dev
cmake -S cpp -B build
cmake --build build -j
```

### Использование mp709-cli

```bash
./build/mp709-cli info          # family, firmware, id, состояние
./build/mp709-cli status        # on/off
./build/mp709-cli on            # включить
./build/mp709-cli off           # выключить
./build/mp709-cli toggle        # переключить
./build/mp709-cli --id 4399 on  # конкретное реле по hardware id
```

Коды возврата: `0` — успех, `1` — ошибка устройства/USB, `2` — ошибка в аргументах.

### Подключение библиотеки к своему проекту

Вариант 1 — исходники в своём репозитории:

```cmake
add_subdirectory(cpp)
target_link_libraries(your_app PRIVATE mp709::mp709)
```

Вариант 2 — установка и `find_package`:

```bash
cmake --install build --prefix /your/prefix
```

```cmake
find_package(mp709 CONFIG REQUIRED)  # CMAKE_PREFIX_PATH=/your/prefix
target_link_libraries(your_app PRIVATE mp709::mp709)
```

### Пример кода

```cpp
#include <mp709/mp709.hpp>
#include <iostream>

int main() {
  try {
    mp709::Relay relay;          // первое найденное реле
    // mp709::Relay relay(4399); // или по hardware id

    auto info = relay.getInfo(); // family, firmwareVersion, id
    relay.setOn(true);           // включить
    bool on = relay.isOn();      // текущее состояние
    relay.toggle();              // переключить
  } catch (const mp709::Error& e) {
    std::cerr << "error: " << e.what() << std::endl;
    return 1;
  }
}
```

Публичный заголовок `mp709/mp709.hpp` не тянет libusb в ваш код. Все ошибки (устройство не найдено, нет прав, сбой USB) прилетают исключением `mp709::Error`.

---

## Linux: права доступа (udev)

Чтобы работать с реле без root, установите правило из репозитория:

```bash
sudo cp 99-mp709.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

Правило открывает доступ и для libusb-бэкенда (`/dev/bus/usb/...`), и для hidraw (`/dev/hidraw*`).

## WSL: проброс устройства с Windows

WSL2 не видит USB напрямую, нужен [usbipd-win](https://github.com/dorssel/usbipd-win):

```powershell
usbipd list                              # найти BUSID реле (16c0:05df)
usbipd bind --busid 1-1                  # один раз, из консоли администратора
usbipd attach --wsl --busid 1-1          # пробросить в WSL
usbipd detach --busid 1-1                # вернуть обратно в Windows
```

Нюансы:

- Пока устройство присоединено к WSL, оно недоступно из Windows (и наоборот).
- В ядре WSL нет модуля `hidraw`, `/dev/hidraw*` не появляется — это нормально: и Python (`hidapi`), и C++-библиотека работают через libusb напрямую.
- VPN/фаервол может мешать пробросу (нужен TCP-порт 3240) — при ошибках attach отключите VPN.
- Перед `attach` дистрибутив WSL должен быть запущен.
