# FOC48SilaServer - the SiLA 2 front end of the FOC48 imager.
#
# Build (Visual Studio 2026 / MSVC 19.5x, C++23, vcpkg):
#
#   cmake -S sila -B build/sila -G Ninja ^
#         -DCMAKE_BUILD_TYPE=Release ^
#         -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
#   cmake --build build/sila
#
# sila_cxx (https://gitlab.com/SiLA2/sila_cxx) must be installed into the same
# prefix/vcpkg tree so that find_package(sila_cxx CONFIG) succeeds.
cmake_minimum_required(VERSION 3.28)
project(foc48_sila LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(sila_cxx CONFIG REQUIRED)

# The feature definition is the contract with the client: it lives in the main
# repository (features/) so both implementations share one file.
sila_add_features(foc48_features
	FDL "${CMAKE_CURRENT_SOURCE_DIR}/../features/FOC48Controller.sila.xml")

add_library(foc48_control STATIC
	src/Foc48Pipe.cpp
	src/Foc48Controller.cpp)
target_include_directories(foc48_control PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(foc48_control PUBLIC foc48_features)

add_executable(FOC48SilaServer src/main.cpp)
target_link_libraries(FOC48SilaServer PRIVATE foc48_control)

# The GUI client: a pure SiLA 2 client of FOC48SilaServer (plain Win32).
option(FOC48_BUILD_GUI "Build the FOC48SilaGui client window" ON)
if(FOC48_BUILD_GUI)
	add_executable(FOC48SilaGui WIN32
		gui/main.cpp
		gui/MainWindow.cpp
		gui/SilaSession.cpp)
	target_include_directories(FOC48SilaGui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/gui")
	target_link_libraries(FOC48SilaGui PRIVATE foc48_features)
endif()

# A tiny SiLA client used to check a running server (not shipped).
option(FOC48_BUILD_SELFTEST "Build the SiLA client used to test the server" ON)
if(FOC48_BUILD_SELFTEST)
	add_executable(foc48-sila-selftest src/selftest.cpp)
	target_link_libraries(foc48-sila-selftest PRIVATE foc48_features)
endif()
