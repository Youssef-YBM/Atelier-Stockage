// =============================================================================
//  TestUtil.hpp — Outils communs aux tests
// =============================================================================
#pragma once

#include "storage/IStorage.hpp"
#include "storage/Sensor.hpp"

#include <gtest/gtest.h>

#include <string>

namespace testutil {

/// Capteur valide et déterministe : ses champs dépendent de l'id.
inline storage::Sensor sensor(int id, std::string type = "speed", bool active = true,
                              std::string location = "A1-Nord", double value = 50.0) {
    storage::Sensor s;
    s.id        = id;
    s.name      = "S-" + std::to_string(id);
    s.location  = std::move(location);
    s.type      = std::move(type);
    s.speed     = value;
    s.flow      = 1000.0 + id;
    s.occupancy = 20.0;
    s.value     = value;
    s.timestamp = 1000LL + id;   // calcul en 64 bits : `1000 + id` déborde pour id = INT_MAX (trouvé par UBSan)
    s.active    = active;
    return s;
}

/// Affiche "Tree", "Hash", "Hybrid" dans les noms des tests paramétrés.
inline std::string kindName(const testing::TestParamInfo<storage::StorageKind>& info) {
    switch (info.param) {
        case storage::StorageKind::Tree:   return "Tree";
        case storage::StorageKind::Hash:   return "Hash";
        case storage::StorageKind::Hybrid: return "Hybrid";
    }
    return "Unknown";
}

#define ALL_STORAGE_KINDS \
    testing::Values(storage::StorageKind::Tree, storage::StorageKind::Hash, storage::StorageKind::Hybrid)

} // namespace testutil
