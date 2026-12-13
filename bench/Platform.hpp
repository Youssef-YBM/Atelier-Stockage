// =============================================================================
//  Platform.hpp — Informations machine, épinglage CPU, mémoire du processus
// =============================================================================
//
//  Tout ce qui est écrit dans run_info.txt provient du système, et non d'une
//  valeur saisie à la main : modèle (BIOS), CPU, cœurs P/E, RAM, OS, secteur
//  branché ou non, plan d'alimentation. Le rapport peut donc citer ces lignes
//  telles quelles.
// =============================================================================
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace bench {

struct MachineInfo {
    std::vector<std::pair<std::string, std::string>> fields;   ///< (clé, valeur), dans l'ordre
    void add(std::string k, std::string v) { fields.emplace_back(std::move(k), std::move(v)); }
};

/// Collecte les informations matérielles et système.
MachineInfo collectMachineInfo();

/// Épingle le thread courant sur UN processeur logique de la classe la plus
/// performante (P-core sur Alder Lake) et monte la priorité du processus.
/// Renvoie une description de ce qui a été fait (pour run_info.txt).
std::string pinToPerformanceCore(bool enable);

/// Mémoire privée validée du processus (octets), ou 0 si non disponible.
/// Windows : PROCESS_MEMORY_COUNTERS_EX::PrivateUsage.
std::size_t processPrivateBytes();

/// Pic de l'ensemble de travail (octets), ou 0 si non disponible.
std::size_t processPeakWorkingSet();

/// true si la machine est sur secteur (ou si l'information est indisponible).
bool onAcPower();

} // namespace bench
