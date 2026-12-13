// =============================================================================
//  SampleData.hpp — Génération de capteurs réalistes (console, tests, bench)
// =============================================================================
//
//  Reproductibilité : on utilise std::mt19937_64 avec une graine FIXE. Note :
//  l'algorithme mt19937_64 est normalisé, mais pas les distributions
//  (uniform_real_distribution…). Les valeurs sont donc identiques d'une
//  exécution à l'autre avec le même compilateur, mais pas forcément entre GCC
//  et MSVC. Les clés des benchmarks sont générées sans distribution (voir
//  phase 4), elles restent donc identiques partout.
// =============================================================================
#pragma once

#include "storage/Sensor.hpp"

#include <random>

namespace storage {

/// Capteur VALIDE (il passe Validator::check) avec l'id donné.
[[nodiscard]] Sensor makeSampleSensor(int id, std::mt19937_64& rng);

} // namespace storage
