// =============================================================================
//  Validator.hpp — Règles de validation des capteurs        (M06, T08)
// =============================================================================
//
//  | Champ      | Règle                                              |
//  |------------|----------------------------------------------------|
//  | id         | > 0                                                |
//  | name       | non vide, <= 64 caractères                         |
//  | location   | non vide, <= 64 caractères                         |
//  | type       | ∈ { speed, flow, occupancy, mixed }                |
//  | speed      | fini, dans [0, 300]      (km/h)                    |
//  | flow       | fini, dans [0, 10000]    (véhicules/h)             |
//  | occupancy  | fini, dans [0, 100]      (%)                       |
//  | value      | fini (pas de NaN ni d'infini)                      |
//  | timestamp  | >= 0                                               |
//
//  Comportement sur donnée incorrecte : InvalidSensorError est levée AVANT toute
//  modification du stockage, donc le moteur reste dans son état précédent.
//  Le message liste TOUS les champs fautifs, pas seulement le premier.
// =============================================================================
#pragma once

#include "storage/Sensor.hpp"

#include <string>
#include <vector>

namespace storage {

class Validator {
public:
    static constexpr std::size_t kMaxTextLength = 64;
    static constexpr double kMaxSpeed     = 300.0;
    static constexpr double kMaxFlow      = 10000.0;
    static constexpr double kMaxOccupancy = 100.0;

    /// Liste des problèmes détectés (vide si le capteur est valide).
    [[nodiscard]] static std::vector<std::string> problems(const Sensor& s);

    /// true si le capteur respecte toutes les règles.
    [[nodiscard]] static bool isValid(const Sensor& s);

    /// Lève InvalidSensorError (message = tous les problèmes) si le capteur est invalide.
    static void check(const Sensor& s);

    /// true si `t` est un type de capteur reconnu.
    [[nodiscard]] static bool isKnownType(const std::string& t) noexcept;
};

} // namespace storage
