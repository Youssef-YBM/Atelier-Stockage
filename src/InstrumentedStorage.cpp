// =============================================================================
//  InstrumentedStorage.cpp
// =============================================================================
#include "storage/InstrumentedStorage.hpp"

#include <algorithm>
#include <exception>
#include <stdexcept>

namespace storage {

namespace {

/// Chronomètre RAII : démarre à la construction, enregistre à la destruction.
/// Comme le destructeur s'exécute aussi pendant la propagation d'une exception,
/// une opération qui lève est quand même comptée et chronométrée (M01). On
/// détecte ce cas en comparant std::uncaught_exceptions() avant et après.
class ScopedOpTimer {
public:
    explicit ScopedOpTimer(OpMetrics& m) noexcept
        : m_(m), start_(std::chrono::steady_clock::now()),
          exceptionsAtStart_(std::uncaught_exceptions()) {}

    ~ScopedOpTimer() {
        const auto ns = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start_).count());
        ++m_.calls;
        m_.totalNs += ns;
        m_.maxNs = std::max(m_.maxNs, ns);
        if (std::uncaught_exceptions() > exceptionsAtStart_) ++m_.errors;
    }

    ScopedOpTimer(const ScopedOpTimer&)            = delete;
    ScopedOpTimer& operator=(const ScopedOpTimer&) = delete;

private:
    OpMetrics&                            m_;
    std::chrono::steady_clock::time_point start_;
    int                                   exceptionsAtStart_;
};

} // namespace

InstrumentedStorage::InstrumentedStorage(std::unique_ptr<IStorage> inner)
    : inner_(std::move(inner)) {
    if (!inner_) throw std::invalid_argument("InstrumentedStorage : strategie nulle");
}

bool InstrumentedStorage::put(const Sensor& s) {
    ScopedOpTimer t(metrics_.put);
    const bool inserted = inner_->put(s);
    ++(inserted ? metrics_.putInserts : metrics_.putReplaces);
    return inserted;
}

void InstrumentedStorage::add(const Sensor& s) {
    ScopedOpTimer t(metrics_.add);
    inner_->add(s);
}

void InstrumentedStorage::update(const Sensor& s) {
    ScopedOpTimer t(metrics_.update);
    inner_->update(s);
}

bool InstrumentedStorage::erase(int id) {
    ScopedOpTimer t(metrics_.erase);
    const bool removed = inner_->erase(id);
    if (removed) ++metrics_.eraseHits;
    return removed;
}

const Sensor* InstrumentedStorage::get(int id) const {
    ScopedOpTimer t(metrics_.get);
    const Sensor* p = inner_->get(id);
    ++(p ? metrics_.getHits : metrics_.getMisses);
    return p;
}

std::vector<int> InstrumentedStorage::range(int lo, int hi) const {
    ScopedOpTimer t(metrics_.range);
    return inner_->range(lo, hi);
}

void InstrumentedStorage::forEachOrdered(SensorVisitor visit) const {
    ScopedOpTimer t(metrics_.forEachOrdered);
    inner_->forEachOrdered(visit);
}

void InstrumentedStorage::forEach(SensorVisitor visit) const {
    ScopedOpTimer t(metrics_.forEach);
    inner_->forEach(visit);
}

void InstrumentedStorage::clear() noexcept {
    ScopedOpTimer t(metrics_.clear);   // le destructeur du timer ne lève pas
    inner_->clear();
}

} // namespace storage
