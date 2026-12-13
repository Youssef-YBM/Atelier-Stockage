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
#  Benchmarks (jamais sous sanitizers : les mesures n'auraient aucun sens)
# -----------------------------------------------------------------------------
if(NOT SS_SANITIZE)
  add_executable(storage_bench bench/bench_main.cpp bench/Platform.cpp)
  target_link_libraries(storage_bench PRIVATE storage_core)
  if(WIN32)
    target_link_libraries(storage_bench PRIVATE psapi powrprof)   # mémoire processus, plan d'alimentation
  endif()
  # Type de build et options EFFECTIVES, recopiés dans run_info.txt
  string(TOUPPER "${CMAKE_BUILD_TYPE}" _ss_bt)
  target_compile_definitions(storage_bench PRIVATE
    SS_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
    SS_CXX_FLAGS="${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${_ss_bt}}")
endif()

# -----------------------------------------------------------------------------
#  M03 : exemple distinct shared_ptr / weak_ptr
# -----------------------------------------------------------------------------
add_executable(shared_weak_demo examples/shared_weak_demo.cpp)
target_link_libraries(shared_weak_demo PRIVATE storage_core)

# -----------------------------------------------------------------------------
#  Audit mémoire C1–C8
#   audit_cX      : version CORRIGÉE (toujours construite, sans UB)
#   audit_cX_bug  : version BOGUÉE (-DAUDIT_BUG), seulement si SS_AUDIT_BUGS=ON.
#                   Comportement indéfini VOLONTAIRE : à exécuter sous sanitizers.
# -----------------------------------------------------------------------------
option(SS_AUDIT_BUGS "Construire aussi les versions boguees des cas d'audit" OFF)
find_package(Threads REQUIRED)

set(SS_AUDIT_CASES
  c1_erase_iterator c2_rehash_iterator c3_dangling_observer c4_shared_cycle
  c5_pmr_lifetime c6_two_index_exception c7_recursive_destruction c8_data_race)

foreach(case IN LISTS SS_AUDIT_CASES)
  set(variants audit_${case})
  if(SS_AUDIT_BUGS)
    list(APPEND variants audit_${case}_bug)
  endif()
  foreach(target IN LISTS variants)
    add_executable(${target} audit/${case}.cpp)
    target_link_libraries(${target} PRIVATE storage_core Threads::Threads)
    if(target MATCHES "_bug$")
      target_compile_definitions(${target} PRIVATE AUDIT_BUG)
    endif()
  endforeach()
endforeach()

# C2 : le bug n'est pas un accès mémoire invalide (ASan ne le voit pas). Il est
# détecté par les itérateurs vérifiés de libstdc++ (_GLIBCXX_DEBUG). Ce fichier
# n'échange aucun conteneur avec storage_core, donc le changement d'ABI est sans risque.
if(SS_AUDIT_BUGS AND NOT MSVC)
  target_compile_definitions(audit_c2_rehash_iterator_bug PRIVATE _GLIBCXX_DEBUG)
endif()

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
