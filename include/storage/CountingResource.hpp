// =============================================================================
//  CountingResource.hpp — memory_resource instrumentée + injection de fautes
// =============================================================================
//
//  Rôle 1 : INSTRUMENTATION. Elle compte tout ce qui passe par elle :
//     allocations, désallocations, octets cumulés, octets vivants, pic.
//  Rôle 2 : INJECTION DE FAUTES. failAfter(n) laisse passer n allocations, puis
//     lève std::bad_alloc à la suivante. Cela permet de tester le rollback de
//     HybridStorage (cas C6) et la garantie forte de la migration.
//
//  Elle ne fait que transmettre à une ressource « amont » (upstream). On peut
//  donc la placer à deux niveaux pour mesurer deux choses différentes :
//
//   (a) DEVANT un pool : ce que DEMANDE le conteneur
//         conteneur → CountingResource → pool → new_delete
//   (b) DERRIÈRE un pool : ce que le pool demande réellement au système
//         conteneur → pool → CountingResource → new_delete
//   (c) l'empreinte réelle du processus se mesure à part (OS : PrivateUsage).
//
//  ⚠ Non thread-safe (compteurs non atomiques), comme
//    unsynchronized_pool_resource. Elle ne doit être utilisée que depuis un seul thread.
//  ⚠ Durée de vie (C5) : elle doit survivre à TOUS les conteneurs qui l'utilisent.
//    Elle ne possède pas la mémoire : c'est l'amont qui la possède.
// =============================================================================
#pragma once

#include <cstddef>
#include <memory_resource>
#include <optional>

namespace storage {

struct AllocStats {
    std::size_t allocs     = 0;   ///< nombre d'appels à allocate()
    std::size_t deallocs   = 0;   ///< nombre d'appels à deallocate()
    std::size_t bytesTotal = 0;   ///< octets alloués cumulés (jamais décrémenté)
    std::size_t bytesLive  = 0;   ///< octets actuellement alloués (alloués - libérés)
    std::size_t peakLive   = 0;   ///< maximum atteint par bytesLive
    std::size_t injected   = 0;   ///< nombre de bad_alloc injectés
};

class CountingResource final : public std::pmr::memory_resource {
public:
    explicit CountingResource(
        std::pmr::memory_resource* upstream = std::pmr::new_delete_resource()) noexcept
        : upstream_(upstream) {}

    // Non copiable : deux copies compteraient chacune la moitié des opérations,
    // et un conteneur pourrait libérer via l'une ce qu'il a alloué via l'autre.
    CountingResource(const CountingResource&)            = delete;
    CountingResource& operator=(const CountingResource&) = delete;

    [[nodiscard]] const AllocStats& stats() const noexcept { return stats_; }

    /// Remet les compteurs CUMULÉS à zéro. bytesLive est conservé, car c'est
    /// un état réel (de la mémoire encore allouée), pas une statistique.
    void resetCounters() noexcept;

    /// Les `n` prochaines allocations réussissent, la (n+1)-ième lève bad_alloc.
    /// La panne est à un coup : elle se désarme d'elle-même après avoir levé.
    void failAfter(std::size_t n) noexcept { remainingBeforeFailure_ = n; }
    void disarm() noexcept { remainingBeforeFailure_.reset(); }
    [[nodiscard]] bool armed() const noexcept { return remainingBeforeFailure_.has_value(); }

    [[nodiscard]] std::pmr::memory_resource* upstream() const noexcept { return upstream_; }

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override;
    void  do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override;
    bool  do_is_equal(const std::pmr::memory_resource& other) const noexcept override;

    std::pmr::memory_resource* upstream_;
    AllocStats                 stats_{};
    std::optional<std::size_t> remainingBeforeFailure_{};
};

} // namespace storage
