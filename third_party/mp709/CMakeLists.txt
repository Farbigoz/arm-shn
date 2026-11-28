cmake_minimum_required(VERSION 3.16)

project(mp709 VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# ---------------------------------------------------------------------------
# Dependency: libusb-1.0 (Debian/Ubuntu package: libusb-1.0-0-dev)
# ---------------------------------------------------------------------------
option(STATIC_LIBUSB "Link libudev for static libusb builds" OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)

# ---------------------------------------------------------------------------
# Target 1: library (static by default, -DBUILD_SHARED_LIBS=ON for shared)
# ---------------------------------------------------------------------------
add_library(mp709 src/mp709.cpp)
add_library(mp709::mp709 ALIAS mp709)

target_compile_features(mp709 PUBLIC cxx_std_17)
target_include_directories(mp709 PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
# PRIVATE is fine even for a static library: CMake exports the dependency
# as $<LINK_ONLY:...>, so consumers link libusb without inheriting headers.
target_link_libraries(mp709 PRIVATE PkgConfig::LIBUSB)
# АРМ-ШН (v1.0.6): статическая libusb требует libudev (udev-enumerate
# в linux_udev.o). На дистрибутивах, где libusb-1.0-0-dev кладёт .a,
# без этого consumer не линкуется; udev идёт ПОСЛЕ libusb в команде
# линковки (порядок критичен для статических библиотек)
if (STATIC_LIBUSB)
  target_link_libraries(mp709 PUBLIC udev)
endif()

# ---------------------------------------------------------------------------
# Target 2: command line application
# ---------------------------------------------------------------------------
add_executable(mp709-cli src/cli.cpp)
target_link_libraries(mp709-cli PRIVATE mp709::mp709)

# ---------------------------------------------------------------------------
# Installation + CMake package for find_package(mp709 CONFIG REQUIRED)
# ---------------------------------------------------------------------------
install(TARGETS mp709 mp709-cli
  EXPORT mp709Targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(EXPORT mp709Targets
  FILE mp709Targets.cmake
  NAMESPACE mp709::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/mp709)

configure_package_config_file(
  cmake/mp709Config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/mp709Config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/mp709)

write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/mp709ConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)

install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/mp709Config.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/mp709ConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/mp709)
