cmake_minimum_required(VERSION 3.20)
project(cursor-plan-usage-windows VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_library(cpu_sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories(cpu_sqlite PUBLIC third_party/sqlite)
target_compile_definitions(cpu_sqlite PUBLIC
  SQLITE_OMIT_LOAD_EXTENSION
  SQLITE_DQS=0
  SQLITE_DEFAULT_MEMSTATUS=0
  SQLITE_THREADSAFE=1
  SQLITE_TEMP_STORE=2
  SQLITE_DEFAULT_MMAP_SIZE=0
)
if(MSVC)
  target_compile_options(cpu_sqlite PRIVATE /w)
else()
  target_compile_options(cpu_sqlite PRIVATE -w)
  find_package(Threads REQUIRED)
  target_link_libraries(cpu_sqlite PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

set(CPU_PORTABLE_SOURCES
  src/portable/alerts.cpp
  src/portable/api_parse.cpp
  src/portable/base64.cpp
  src/portable/billing.cpp
  src/portable/crypto.cpp
  src/portable/jwt.cpp
  src/portable/log.cpp
  src/portable/on_demand.cpp
  src/portable/paths.cpp
  src/portable/present.cpp
  src/portable/projection.cpp
  src/portable/redact.cpp
  src/portable/safe_storage.cpp
  src/portable/settings.cpp
  src/portable/state_db.cpp
  src/portable/token_expiry.cpp
  src/portable/usage_fetcher.cpp
  src/portable/usage_tracker.cpp
)

add_library(cpu_core STATIC ${CPU_PORTABLE_SOURCES})
target_include_directories(cpu_core PUBLIC src/portable third_party)
target_link_libraries(cpu_core PUBLIC cpu_sqlite)
if(MSVC)
  target_compile_options(cpu_core PRIVATE /W4 /EHsc /utf-8)
else()
  target_compile_options(cpu_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(cpu_tests
  tests/test_main.cpp
)
target_link_libraries(cpu_tests PRIVATE cpu_core)
target_include_directories(cpu_tests PRIVATE tests)
target_compile_definitions(cpu_tests PRIVATE
  CPU_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures"
)
if(MSVC)
  target_compile_options(cpu_tests PRIVATE /W4 /EHsc /utf-8)
else()
  target_compile_options(cpu_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_test(NAME portable COMMAND cpu_tests)
