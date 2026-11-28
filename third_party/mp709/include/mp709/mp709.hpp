// MP709 USB relay control library.
//
// Public API. Does not expose libusb: consumers only need this header.
#pragma once

#include <cstdint>
#include <memory>
#include <stdexcept>

namespace mp709 {

inline constexpr std::uint16_t kVendorId  = 0x16C0;
inline constexpr std::uint16_t kProductId = 0x05DF;

/// Any failure (device not found, USB error, ...) is reported via this type.
class Error : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

/// Static device information reported by the firmware.
struct Info {
  int family = 0;
  int firmwareVersion = 0;
  std::uint32_t id = 0;
};

/// A single MP709 relay.
///
///   mp709::Relay relay;        // first relay found
///   relay.setOn(true);
///   bool on = relay.isOn();
///
///   mp709::Relay other(4399);  // relay with a specific hardware id
class Relay {
public:
  /// Opens the first available MP709. Throws mp709::Error if none is found.
  Relay();

  /// Opens the relay with the given hardware id (see Info::id).
  /// Throws mp709::Error if there is no relay with this id.
  explicit Relay(std::uint32_t id);

  ~Relay();

  Relay(Relay&& other) noexcept;
  Relay& operator=(Relay&& other) noexcept;

  Relay(const Relay&) = delete;
  Relay& operator=(const Relay&) = delete;

  bool isOpen() const noexcept;

  Info getInfo();

  /// Current contact state: true = ON, false = OFF.
  bool isOn();

  void setOn(bool on);
  void toggle();

private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace mp709
