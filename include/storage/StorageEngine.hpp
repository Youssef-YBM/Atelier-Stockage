// =============================================================================
//  StorageEngine.hpp — Pattern FACADE : l'API unique du moteur
// =============================================================================
//
//  Le client (console, tests) ne voit que StorageEngine. Cette classe :
//   1. VALIDE toute donnée entrante (Validator) AVANT de toucher au stockage ;
//   2. traduit les opérations métier (F01–F11) en appels IStorage ;
//   3. implémente UNE SEULE FOIS ce qui est commun aux 3 stratégies :
//      filtrage (F08), statistiques (F09), migration de stratégie (F11) ;
//   4. POSSÈDE la stratégie courante via std::unique_ptr<IStorage> (M02).
//
//  Sûreté (M05) : la Facade ne renvoie jamais de pointeur interne. find(),
//  range(), filter()… renvoient des COPIES (std::optional<Sensor>,
//  std::vector<Sensor>). Le client ne peut donc pas garder une référence
//  pendante après une modification.
//
//  Copie : interdite (unique_ptr). Déplacement : autorisé (transfert de propriété).
//  Un moteur « déplacé-depuis » ne possède plus de stratégie : on peut seulement
//  le détruire ou lui affecter un autre moteur (règle habituelle en C++).
// =============================================================================
#pragma once

#include "storage/IStorage.hpp"
#include "storage/InstrumentedStorage.hpp"
#include "storage/Sensor.hpp"
#include "storage/StorageFactory.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace storage {

/// Critères de filtrage (F08) : un critère absent est ignoré, et les
/// critères présents sont combinés par ET.
struct SensorFilter {
    std::optional<std::string> type{};
    std::optional<bool>        active{};
    std::optional<std::string> location{};
};

/// Statistiques (F09). Sur un moteur vide, toutes les moyennes valent 0
/// (pas de division par zéro) : tester total == 0 pour distinguer ce cas.
struct SensorStats {
    std::size_t total    = 0;
    std::size_t active   = 0;
    std::size_t inactive = 0;
    double meanValue     = 0.0;
    double meanSpeed     = 0.0;
    double meanFlow      = 0.0;
    double meanOccupancy = 0.0;
};

class StorageEngine {
public:
    explicit StorageEngine(StorageKind kind = StorageKind::Tree, StorageOptions opt = {});

    StorageEngine(const StorageEngine&)            = delete;
    StorageEngine& operator=(const StorageEngine&) = delete;
    StorageEngine(StorageEngine&&) noexcept            = default;
    StorageEngine& operator=(StorageEngine&&) noexcept = default;
    ~StorageEngine() = default;   // unique_ptr libère la stratégie (RAII, M08)

    // ---- CRUD ---------------------------------------------------------------
    void add(const Sensor& s);                         // F01 : DuplicateKeyError si présent
    bool put(const Sensor& s);                         // F01 : insère ou remplace
    [[nodiscard]] std::optional<Sensor> find(int id) const;   // F02 : copie sûre
    [[nodiscard]] bool contains(int id) const;
    void update(int id, const SensorPatch& patch);     // F03 : KeyNotFound / InvalidSensor
    bool remove(int id);                               // F04

    // ---- Consultation -------------------------------------------------------
    [[nodiscard]] std::vector<Sensor> all() const;          // F05 (ordre non spécifié)
    [[nodiscard]] std::vector<Sensor> allOrdered() const;   // F06 (id croissant)
    [[nodiscard]] std::vector<Sensor> range(int lo, int hi) const;   // F07 (inclusif)
    [[nodiscard]] std::vector<Sensor> filter(const SensorFilter& f) const;  // F08 (trié par id)
    [[nodiscard]] SensorStats stats() const;                // F09

    // ---- Gestion ------------------------------------------------------------
    void reset();                                      // F10 : vide ET libère
    void switchStrategy(StorageKind kind);             // F11 : migration sans perte
    [[nodiscard]] StorageKind kind() const noexcept { return kind_; }
    [[nodiscard]] std::string_view strategyName() const noexcept { return storage_->name(); }
    [[nodiscard]] std::size_t size() const noexcept { return storage_->size(); }
    [[nodiscard]] bool validate() const { return storage_->validate(); }

    /// Accès en lecture seule à la stratégie (benchmarks, diagnostic).
    [[nodiscard]] const IStorage& storage() const noexcept { return *storage_; }

    /// Le Decorator d'instrumentation, ou nullptr si le moteur n'est pas instrumenté.
    /// Pointeur observateur : il devient invalide après reset() ou switchStrategy().
    [[nodiscard]] const InstrumentedStorage* instrumentation() const noexcept {
        return dynamic_cast<const InstrumentedStorage*>(storage_.get());
    }

private:
    StorageKind               kind_;
    StorageOptions            opt_;
    std::unique_ptr<IStorage> storage_;   // jamais nul (invariant de la Facade)
};

} // namespace storage
