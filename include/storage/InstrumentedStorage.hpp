// =============================================================================
//  InstrumentedStorage.hpp — Pattern DECORATOR : mesures sans toucher au stockage
// =============================================================================
//
//  InstrumentedStorage EST un IStorage (même interface) et POSSÈDE un autre
//  IStorage (unique_ptr). Chaque appel est :
//     1. chronométré (std::chrono::steady_clock) ;
//     2. compté (nombre d'appels, succès/échecs de get, insertions/remplacements…) ;
//     3. transmis tel quel à la stratégie enveloppée.
//
//  Aucune ligne de TreeStorage, HashStorage ou HybridStorage n'est modifiée :
//  c'est le principe ouvert/fermé. On peut envelopper n'importe quelle
//  stratégie, et même un autre Decorator.
//
//  Compromis : deux appels à steady_clock::now() par opération (quelques
//  dizaines de ns), plus une indirection virtuelle supplémentaire. Ce surcoût
//  est MESURÉ par le benchmark B06 (avec ou sans Decorator).
//
//  ⚠ Les compteurs sont modifiés même dans les méthodes const (get, range…),
//    d'où `mutable`. Ils ne sont pas atomiques : pas d'accès concurrent.
// =============================================================================
#pragma once

#include "storage/IStorage.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace storage {

/// Statistiques d'UNE opération.
struct OpMetrics {
    std::uint64_t calls   = 0;   ///< nombre d'appels
    std::uint64_t errors  = 0;   ///< appels terminés par une exception
    std::uint64_t totalNs = 0;   ///< durée cumulée
    std::uint64_t maxNs   = 0;   ///< pire latence observée

    [[nodiscard]] double meanNs() const noexcept {
        return calls ? static_cast<double>(totalNs) / static_cast<double>(calls) : 0.0;
    }
};

/// Ensemble des métriques collectées par le Decorator.
struct StorageMetrics {
    OpMetrics put, add, update, erase, get, range, forEachOrdered, forEach, clear;
    std::uint64_t getHits      = 0;   ///< get() ayant trouvé la clé
    std::uint64_t getMisses    = 0;   ///< get() n'ayant pas trouvé la clé
    std::uint64_t putInserts   = 0;   ///< put() ayant inséré
    std::uint64_t putReplaces  = 0;   ///< put() ayant remplacé
    std::uint64_t eraseHits    = 0;   ///< erase() ayant supprimé
};

class InstrumentedStorage final : public IStorage {
public:
    /// @param inner  stratégie enveloppée (non nulle) ; le Decorator en devient propriétaire.
    explicit InstrumentedStorage(std::unique_ptr<IStorage> inner);

    bool put(const Sensor& s) override;
    void add(const Sensor& s) override;
    void update(const Sensor& s) override;
    bool erase(int id) override;

    [[nodiscard]] const Sensor* get(int id) const override;
    [[nodiscard]] std::vector<int> range(int lo, int hi) const override;
    void forEachOrdered(SensorVisitor visit) const override;
    void forEach(SensorVisitor visit) const override;

    [[nodiscard]] std::size_t size() const noexcept override { return inner_->size(); }
    void clear() noexcept override;
    [[nodiscard]] bool validate() const override { return inner_->validate(); }
    /// Même nom que la stratégie enveloppée : le Decorator est transparent.
    [[nodiscard]] std::string_view name() const noexcept override { return inner_->name(); }

    [[nodiscard]] const StorageMetrics& metrics() const noexcept { return metrics_; }
    void resetMetrics() noexcept { metrics_ = StorageMetrics{}; }
    [[nodiscard]] const IStorage& inner() const noexcept { return *inner_; }

private:
    std::unique_ptr<IStorage> inner_;
    mutable StorageMetrics    metrics_{};
};

} // namespace storage
