// =============================================================================
//  Sensor.cpp — applyPatch, affichage, nom des stratégies
// =============================================================================
#include "storage/IStorage.hpp"
#include "storage/Sensor.hpp"

#include <iomanip>
#include <ostream>

namespace storage {

Sensor applyPatch(const Sensor& base, const SensorPatch& p) {
    Sensor out = base; // COPIE : l'original reste intact quoi qu'il arrive
    if (p.name)      out.name      = *p.name;
    if (p.location)  out.location  = *p.location;
    if (p.type)      out.type      = *p.type;
    if (p.speed)     out.speed     = *p.speed;
    if (p.flow)      out.flow      = *p.flow;
    if (p.occupancy) out.occupancy = *p.occupancy;
    if (p.value)     out.value     = *p.value;
    if (p.timestamp) out.timestamp = *p.timestamp;
    if (p.active)    out.active    = *p.active;
    return out;      // NRVO : pas de copie supplémentaire
}

std::ostream& operator<<(std::ostream& os, const Sensor& s) {
    // Sauvegarde puis restauration du formatage du flux : on ne laisse pas
    // de modification visible chez l'appelant (petit RAII manuel).
    const auto oldFlags = os.flags();
    const auto oldPrec  = os.precision();
    os << "#" << std::setw(6) << s.id << " | " << std::left
       << std::setw(16) << s.name << " | " << std::setw(14) << s.location << " | "
       << std::setw(9) << s.type << std::right << std::fixed << std::setprecision(2)
       << " | v="   << std::setw(7) << s.speed
       << " f="     << std::setw(8) << s.flow
       << " occ="   << std::setw(6) << s.occupancy
       << " val="   << std::setw(8) << s.value
       << " | t="   << s.timestamp
       << " | "     << (s.active ? "actif" : "inactif");
    os.flags(oldFlags);
    os.precision(oldPrec);
    return os;
}

std::string_view toString(StorageKind k) noexcept {
    switch (k) {
        case StorageKind::Tree:   return "tree";
        case StorageKind::Hash:   return "hash";
        case StorageKind::Hybrid: return "hybrid";
    }
    return "unknown";
}

} // namespace storage
