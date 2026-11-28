// MP709 USB relay control library - libusb implementation.
//
// Protocol: HID feature reports over the control endpoint (same as the
// reference mp709.py). No report-id byte is involved at this level:
//   SET_REPORT: bmRequestType 0x21, bRequest 0x09, wValue 0x0300, 7 bytes
//   GET_REPORT: bmRequestType 0xA1, bRequest 0x01, wValue 0x0300, 8 bytes

#include <mp709/mp709.hpp>

#include <libusb-1.0/libusb.h>

#include <array>
#include <cstdio>
#include <string>
#include <vector>

namespace mp709 {
namespace {

constexpr unsigned int kTimeoutMs = 1000;

constexpr std::uint8_t kCmdGetInfo  = 0x1D;
constexpr std::uint8_t kCmdSetPort  = 0xE7;
constexpr std::uint8_t kCmdGetPort  = 0x7E;

std::string usbError(const char* what, int code) {
  std::string msg(what);
  msg += ": ";
  msg += libusb_error_name(code);
  return msg;
}

}  // namespace

class Relay::Impl {
public:
  explicit Impl(std::uint32_t wantedId) {
    int rc = libusb_init(&ctx_);
    if (rc != 0)
      throw Error(usbError("libusb_init failed", rc));

    try {
      openDevice(wantedId);
    } catch (...) {
      libusb_exit(ctx_);
      ctx_ = nullptr;
      throw;
    }
  }

  ~Impl() {
    if (handle_) {
      libusb_release_interface(handle_, kInterface);
      libusb_close(handle_);
    }
    if (ctx_)
      libusb_exit(ctx_);
  }

  bool isOn() {
    sendCommand({kCmdGetPort, 0, 0, 0, 0, 0, 0});
    const auto buf = readReport();
    // The port is ON when both state bytes are 0x00 (OFF = 0x19).
    return buf[1] == buf[2] && buf[1] == 0x00;
  }

  void setOn(bool on) {
    sendCommand({kCmdSetPort, static_cast<std::uint8_t>(on ? 0x00 : 0x19),
                 0, 0, 0, 0, 0});
  }

  void toggle() { setOn(!isOn()); }

  Info getInfo() {
    sendCommand({kCmdGetInfo, 0, 0, 0, 0, 0, 0});
    const auto buf = readReport();
    Info info;
    info.family = buf[1];
    info.firmwareVersion = buf[2] | (buf[3] << 8);
    info.id = static_cast<std::uint32_t>(buf[7]) |
              (static_cast<std::uint32_t>(buf[6]) << 8) |
              (static_cast<std::uint32_t>(buf[5]) << 16) |
              (static_cast<std::uint32_t>(buf[4]) << 24);
    return info;
  }

private:
  static constexpr int kInterface = 0;

  void openDevice(std::uint32_t wantedId) {
    libusb_device** list = nullptr;
    const ssize_t count = libusb_get_device_list(ctx_, &list);
    if (count < 0)
      throw Error(usbError("libusb_get_device_list failed", static_cast<int>(count)));

    std::string lastError = "no MP709 relay found (16c0:05df)";

    for (ssize_t i = 0; i < count; ++i) {
      libusb_device_descriptor desc{};
      if (libusb_get_device_descriptor(list[i], &desc) != 0)
        continue;
      if (desc.idVendor != kVendorId || desc.idProduct != kProductId)
        continue;

      libusb_device_handle* handle = nullptr;
      int rc = libusb_open(list[i], &handle);
      if (rc != 0) {
        lastError = usbError("cannot open MP709 (permissions? see 99-mp709.rules)", rc);
        continue;
      }

      // hid-generic (if present) is detached automatically and re-attached
      // when the interface is released.
      libusb_set_auto_detach_kernel_driver(handle, 1);
      rc = libusb_claim_interface(handle, kInterface);
      if (rc != 0) {
        lastError = usbError("cannot claim MP709 interface", rc);
        libusb_close(handle);
        continue;
      }

      handle_ = handle;
      try {
        if (wantedId != 0 && getInfo().id != wantedId) {
          libusb_release_interface(handle_, kInterface);
          libusb_close(handle_);
          handle_ = nullptr;
          lastError = "no MP709 relay with the requested id";
          continue;
        }
      } catch (const Error& e) {
        lastError = e.what();
        libusb_release_interface(handle_, kInterface);
        libusb_close(handle_);
        handle_ = nullptr;
        continue;
      }

      libusb_free_device_list(list, 1);
      return;  // success
    }

    libusb_free_device_list(list, 1);
    throw Error(lastError);
  }

  void sendCommand(const std::array<std::uint8_t, 7>& cmd) {
    int rc = libusb_control_transfer(handle_,
                                     /*bmRequestType=*/0x21,  // host->dev, class, interface
                                     /*bRequest=*/0x09,       // SET_REPORT
                                     /*wValue=*/0x0300,       // feature report
                                     /*wIndex=*/kInterface,
                                     const_cast<std::uint8_t*>(cmd.data()),
                                     cmd.size(), kTimeoutMs);
    if (rc < 0)
      throw Error(usbError("SET_REPORT failed", rc));
  }

  std::array<std::uint8_t, 8> readReport() {
    std::array<std::uint8_t, 8> buf{};
    int rc = libusb_control_transfer(handle_,
                                     /*bmRequestType=*/0xA1,  // dev->host, class, interface
                                     /*bRequest=*/0x01,       // GET_REPORT
                                     /*wValue=*/0x0300,       // feature report
                                     /*wIndex=*/kInterface,
                                     buf.data(), buf.size(), kTimeoutMs);
    if (rc < 0)
      throw Error(usbError("GET_REPORT failed", rc));
    return buf;
  }

  libusb_context* ctx_ = nullptr;
  libusb_device_handle* handle_ = nullptr;
};

Relay::Relay() : impl_(new Impl(0)) {}
Relay::Relay(std::uint32_t id) : impl_(new Impl(id)) {}
Relay::~Relay() = default;
Relay::Relay(Relay&& other) noexcept = default;
Relay& Relay::operator=(Relay&& other) noexcept = default;

bool Relay::isOpen() const noexcept { return impl_ != nullptr; }
Info Relay::getInfo() { return impl_->getInfo(); }
bool Relay::isOn() { return impl_->isOn(); }
void Relay::setOn(bool on) { impl_->setOn(on); }
void Relay::toggle() { impl_->toggle(); }

}  // namespace mp709
