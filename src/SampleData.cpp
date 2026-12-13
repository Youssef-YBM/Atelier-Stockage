// =============================================================================
//  SampleData.cpp
// =============================================================================
#include "storage/SampleData.hpp"

#include <array>
#include <string>

namespace storage {

Sensor makeSampleSensor(int id, std::mt19937_64& rng) {
    static constexpr std::array<const char*, 4> kTypes{"speed", "flow", "occupancy", "mixed"};
    static constexpr std::array<const char*, 6> kLocations{
        "A1-Nord", "A1-Sud", "Periph-Est", "Periph-Ouest", "Centre", "Port"};

    std::uniform_real_distribution<double> speed(0.0, 130.0);
    std::uniform_real_distribution<double> flow(0.0, 6000.0);
    std::uniform_real_distribution<double> occ(0.0, 100.0);
    std::uniform_int_distribution<int>     pickType(0, 3);
    std::uniform_int_distribution<int>     pickLoc(0, 5);
    std::bernoulli_distribution            isActive(0.85);   // 85 % de capteurs actifs

    Sensor s;
    s.id        = id;
    s.name      = "S-" + std::to_string(id);   // court : tient dans la SSO (<= 15 car.)
    s.location  = kLocations[static_cast<std::size_t>(pickLoc(rng))];
    s.type      = kTypes[static_cast<std::size_t>(pickType(rng))];
    s.speed     = speed(rng);
    s.flow      = flow(rng);
    s.occupancy = occ(rng);
    s.value     = s.speed;   // mesure principale = vitesse
    s.timestamp = 1'700'000'000'000LL + id;
    s.active    = isActive(rng);
    return s;
}

} // namespace storage
