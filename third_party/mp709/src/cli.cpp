// mp709-cli - terminal control utility for the MP709 USB relay.

#include <mp709/mp709.hpp>

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace {

void usage(const char* argv0) {
  std::cerr
      << "Usage: " << argv0 << " [--id N] <command>\n"
      << "\n"
      << "Commands:\n"
      << "  info      show family, firmware version and hardware id\n"
      << "  status    print current relay state (on/off)\n"
      << "  on        switch the relay on\n"
      << "  off       switch the relay off\n"
      << "  toggle    invert the relay state\n"
      << "\n"
      << "Options:\n"
      << "  --id N    control only the relay with hardware id N\n"
      << "            (default: 0 = first relay found)\n";
}

}  // namespace

int main(int argc, char** argv) {
  std::uint32_t id = 0;
  const char* command = nullptr;

  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--id") == 0) {
      if (i + 1 >= argc) {
        std::cerr << "error: --id requires a value\n";
        usage(argv[0]);
        return 2;
      }
      id = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 0));
    } else if (std::strcmp(argv[i], "-h") == 0 ||
               std::strcmp(argv[i], "--help") == 0) {
      usage(argv[0]);
      return 0;
    } else if (command == nullptr) {
      command = argv[i];
    } else {
      std::cerr << "error: unexpected argument '" << argv[i] << "'\n";
      usage(argv[0]);
      return 2;
    }
  }

  if (command == nullptr) {
    usage(argv[0]);
    return 2;
  }

  try {
    mp709::Relay relay(id);

    if (std::strcmp(command, "info") == 0) {
      const auto info = relay.getInfo();
      std::cout << "family: " << info.family << "\n"
                << "firmware: " << info.firmwareVersion << "\n"
                << "id: " << info.id << "\n"
                << "state: " << (relay.isOn() ? "on" : "off") << "\n";
    } else if (std::strcmp(command, "status") == 0) {
      std::cout << (relay.isOn() ? "on" : "off") << "\n";
    } else if (std::strcmp(command, "on") == 0) {
      relay.setOn(true);
      std::cout << "on\n";
    } else if (std::strcmp(command, "off") == 0) {
      relay.setOn(false);
      std::cout << "off\n";
    } else if (std::strcmp(command, "toggle") == 0) {
      relay.toggle();
      std::cout << (relay.isOn() ? "on" : "off") << "\n";
    } else {
      std::cerr << "error: unknown command '" << command << "'\n";
      usage(argv[0]);
      return 2;
    }
  } catch (const mp709::Error& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }

  return 0;
}
