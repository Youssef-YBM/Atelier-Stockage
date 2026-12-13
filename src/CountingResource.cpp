// =============================================================================
//  CountingResource.cpp
// =============================================================================
#include "storage/CountingResource.hpp"

#include <algorithm>
#include <new>

namespace storage {

void CountingResource::resetCounters() noexcept {
    const std::size_t live = stats_.bytesLive;
    stats_                 = AllocStats{};
    stats_.bytesLive       = live;
    stats_.peakLive        = live;
}

void* CountingResource::do_allocate(std::size_t bytes, std::size_t alignment) {
    // Injection de faute : on lève AVANT de toucher à l'amont, donc aucune fuite.
    if (remainingBeforeFailure_) {
        if (*remainingBeforeFailure_ == 0) {
            remainingBeforeFailure_.reset();   // panne à un coup
            ++stats_.injected;
            throw std::bad_alloc();
        }
        --*remainingBeforeFailure_;
    }

    void* p = upstream_->allocate(bytes, alignment);   // peut lever : rien n'est compté
    ++stats_.allocs;
    stats_.bytesTotal += bytes;
    stats_.bytesLive  += bytes;
    stats_.peakLive    = std::max(stats_.peakLive, stats_.bytesLive);
    return p;
}

void CountingResource::do_deallocate(void* p, std::size_t bytes, std::size_t alignment) {
    upstream_->deallocate(p, bytes, alignment);
    ++stats_.deallocs;
    stats_.bytesLive -= bytes;   // pmr fournit la taille exacte lors de la libération
}

bool CountingResource::do_is_equal(const std::pmr::memory_resource& other) const noexcept {
    // Deux ressources sont « égales » si l'une peut libérer ce que l'autre a
    // alloué. Ici, c'est seulement le cas si c'est le même objet (compteurs).
    return this == &other;
}

} // namespace storage
