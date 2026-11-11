cmake_minimum_required(VERSION 3.28)

# Standalone build for the sector bundle tool. It intentionally does not link
# wxWidgets, spdlog or the editor UI: the same core is compiled into rme later.
project(rme-sectors LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(MSVC)
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /W3 /EHsc")
else()
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -Wno-unused-parameter")
endif()

find_package(ZLIB REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

set(SECTOR_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../source")

add_library(sector_core STATIC
	${SECTOR_SOURCE_DIR}/map/sector/sector_geometry.cpp
	${SECTOR_SOURCE_DIR}/map/sector/map_bundle.cpp
	${SECTOR_SOURCE_DIR}/map/sector/houses_index.cpp
	${SECTOR_SOURCE_DIR}/io/otbm/otbm_raw.cpp
	${SECTOR_SOURCE_DIR}/io/sector_bundle_io.cpp
	${SECTOR_SOURCE_DIR}/util/atomic_file.cpp
	${SECTOR_SOURCE_DIR}/util/sha256.cpp
)

target_include_directories(sector_core PUBLIC ${SECTOR_SOURCE_DIR})
target_link_libraries(sector_core PUBLIC ZLIB::ZLIB nlohmann_json::nlohmann_json)

add_executable(rme-sectors
	${SECTOR_SOURCE_DIR}/tools/sectorize_main.cpp
)
target_link_libraries(rme-sectors PRIVATE sector_core)
if(MSVC)
	target_compile_definitions(rme-sectors PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

add_executable(sector-bundle-tests
	${CMAKE_CURRENT_LIST_DIR}/../../tests/test_sector_bundle_cpp.cpp
)
target_link_libraries(sector-bundle-tests PRIVATE sector_core)

enable_testing()
add_test(NAME sector-bundle COMMAND sector-bundle-tests)
