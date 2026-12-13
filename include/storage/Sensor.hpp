// =============================================================================
//  Sensor.hpp — Modèle de données (fusion des deux cahiers des charges)
// =============================================================================
//
//  * Sujet simplifié : id, name, location, type, value, timestamp, active.
//  * Sujet avancé    : SensorData = speed, flow, occupancy.
//  → Un seul enregistrement contient les deux ensembles de champs.
//
//  Sensor est un type VALEUR (agrégat) : copiable, déplaçable, comparable.
//  Les conteneurs le stockent par valeur. Il n'y a ni pointeur ni ressource
//  à gérer à la main : les std::string s'occupent de leur propre mémoire (RAII).
//
//  Règles de validation : voir Validator.hpp (une seule source de vérité).
// =============================================================================
#pragma once

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

namespace storage {

struct Sensor {
    int          id        = 0;      ///< > 0, unique dans le moteur (clé)
    std::string  name{};             ///< non vide, <= 64 caractères
    std::string  location{};         ///< non vide, <= 64 caractères
    std::string  type{};             ///< "speed" | "flow" | "occupancy" | "mixed"
    double       speed     = 0.0;    ///< vitesse moyenne, [0, 300] km/h
    double       flow      = 0.0;    ///< débit, [0, 10000] véhicules/h
    double       occupancy = 0.0;    ///< taux d'occupation, [0, 100] %
    double       value     = 0.0;    ///< dernière mesure principale (sujet simplifié), finie
    std::int64_t timestamp = 0;      ///< horodatage epoch en millisecondes, >= 0
    bool         active    = true;   ///< état du capteur

    /// Égalité champ par champ (générée par le compilateur, C++20).
    /// Remarque : NaN != NaN, mais un Sensor valide ne contient jamais de NaN.
    friend bool operator==(const Sensor&, const Sensor&) = default;
};

/// Modification partielle d'un capteur (F03).
/// Chaque champ absent (std::nullopt) reste inchangé. L'id n'est pas modifiable :
/// changer la clé = supprimer puis réinsérer.
struct SensorPatch {
    std::optional<std::string>  name;
    std::optional<std::string>  location;
    std::optional<std::string>  type;
    std::optional<double>       speed;
    std::optional<double>       flow;
    std::optional<double>       occupancy;
    std::optional<double>       value;
    std::optional<std::int64_t> timestamp;
    std::optional<bool>         active;
};

/// Renvoie une COPIE de `base` avec le patch appliqué.
/// L'original n'est jamais touché : l'appelant valide la copie, puis la publie.
/// C'est le schéma « copier, modifier, valider, échanger » de la garantie forte.
[[nodiscard]] Sensor applyPatch(const Sensor& base, const SensorPatch& patch);

/// Affichage lisible sur une ligne (console, F05).
std::ostream& operator<<(std::ostream& os, const Sensor& s);

} // namespace storage
