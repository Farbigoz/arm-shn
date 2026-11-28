# Автотест логики обрыва кольца ВОЛС (src/FiberDiag.*), без GUI.
#   cmake -S tests/fiber_diag -B build-fiber && cmake --build build-fiber
#   ./build-fiber/test_fiber_diag
cmake_minimum_required(VERSION 3.16)
project(test_fiber_diag LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core)
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
add_executable(test_fiber_diag test_fiber_diag.cpp ${SRC}/FiberDiag.cpp)
target_include_directories(test_fiber_diag PRIVATE ${SRC})
target_link_libraries(test_fiber_diag PRIVATE Qt${QT_VERSION_MAJOR}::Core)
