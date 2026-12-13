# =============================================================================
#  Moteur de stockage en mémoire pour capteurs — C++20
#  Cibles :
#    storage_core   bibliothèque statique (modèle, stratégies, facade…)
#    storage_tests  tests GoogleTest            (option SS_BUILD_TESTS)
#    (phases suivantes : sensor_console, storage_bench, audit_cX)
# =============================================================================
cmake_minimum_required(VERSION 3.20)
project(SensorStorage VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)            # -std=c++20 et non gnu++20
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)    # pour clangd / IntelliSense

option(SS_BUILD_TESTS "Construire les tests GoogleTest" ON)
option(SS_SANITIZE    "Activer ASan + UBSan (Linux/WSL/Docker uniquement)" OFF)
option(SS_PARANOID    "validate() apres chaque mutation (lent : O(n) par op)" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Type de build" FORCE)
endif()

# -----------------------------------------------------------------------------
#  Options de compilation communes (cible INTERFACE réutilisée partout)
# -----------------------------------------------------------------------------
add_library(ss_options INTERFACE)
if(MSVC)
  target_compile_options(ss_options INTERFACE /W4 /permissive- /utf-8)
else()
  target_compile_options(ss_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if(SS_SANITIZE)
  if(MSVC OR MINGW)
    message(FATAL_ERROR "SS_SANITIZE : utiliser Linux (Docker/WSL). MinGW ne fournit pas ASan/UBSan.")
  endif()
  # -fno-sanitize-recover=all : la première erreur UBSan fait échouer le test
  set(_san -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
  target_compile_options(ss_options INTERFACE ${_san} -g)
  target_link_options(ss_options INTERFACE ${_san})
endif()

# -----------------------------------------------------------------------------
#  Bibliothèque principale
# -----------------------------------------------------------------------------
add_library(storage_core STATIC
  src/Sensor.cpp
  src/Validator.cpp
  src/SampleData.cpp
  src/TreeStorage.cpp
  src/HashStorage.cpp
  src/HybridStorage.cpp
  src/StorageFactory.cpp
  src/StorageEngine.cpp
  src/CountingResource.cpp
  src/InstrumentedStorage.cpp
)
target_include_directories(storage_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(storage_core PUBLIC ss_options)
if(SS_PARANOID)
  target_compile_definitions(storage_core PRIVATE SS_PARANOID)
endif()

# -----------------------------------------------------------------------------
#  Application console (démonstration)
# -----------------------------------------------------------------------------
add_executable(sensor_console app/main.cpp)
target_link_libraries(sensor_console PRIVATE storage_core)

# -----------------------------------------------------------------------------
#  Tests
# -----------------------------------------------------------------------------
if(SS_BUILD_TESTS)
  enable_testing()
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)   # MSVC : même CRT que le projet
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)

  add_executable(storage_tests
    tests/test_model.cpp
    tests/test_contract.cpp
    tests/test_differential.cpp
    tests/test_engine.cpp
    tests/test_faults.cpp
    tests/test_pmr.cpp
    tests/test_decorator.cpp
  )
  target_link_libraries(storage_tests PRIVATE storage_core GTest::gtest_main)

  include(GoogleTest)
  gtest_discover_tests(storage_tests DISCOVERY_TIMEOUT 60)
endif()
