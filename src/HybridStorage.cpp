// =============================================================================
//  HybridStorage.cpp
// =============================================================================
#include "storage/HybridStorage.hpp"

#include "storage/Errors.hpp"
#include "storage/detail/Common.hpp"

namespace storage {

HybridStorage::HybridStorage(std::pmr::memory_resource* res, std::size_t expectedSize)
    : data_(res), order_(res) {
    if (expectedSize > 0) data_.reserve(expectedSize);
}

// -----------------------------------------------------------------------------
//  insertNew : cœur de la garantie forte (cas d'audit C6)
// -----------------------------------------------------------------------------
void HybridStorage::insertNew(const Sensor& s) {
    // Étape 1 : index propriétaire. Si ça lève, rien n'a changé.
    auto [it, inserted] = data_.try_emplace(s.id, s);
    // Précondition : la clé était absente (vérifiée par l'appelant).
    (void)inserted;

    // Étape 2 : index ordonné. Si ça lève (bad_alloc du nœud de l'arbre),
    // data_ contient une clé que order_ n'a pas : l'invariant (I1) est violé.
    // On ANNULE donc l'étape 1 avant de propager l'exception.
    try {
        order_.emplace(s.id, &it->second);
    } catch (...) {
        data_.erase(it);   // rollback : erase(iterator) ne lève jamais
        throw;             // l'appelant voit l'exception, l'état est celui d'avant
    }
}

bool HybridStorage::put(const Sensor& s) {
    auto it = data_.find(s.id);
    if (it != data_.end()) {
        // Remplacement : l'objet reste au même endroit, donc le pointeur
        // stocké dans order_ reste correct. Rien à faire côté order_.
        detail::assignStrong(it->second, s);
        SS_CHECK_INVARIANTS();
        return false;
    }
    insertNew(s);
    SS_CHECK_INVARIANTS();
    return true;
}

void HybridStorage::add(const Sensor& s) {
    if (data_.contains(s.id)) throw DuplicateKeyError(s.id);
    insertNew(s);
    SS_CHECK_INVARIANTS();
}

void HybridStorage::update(const Sensor& s) {
    auto it = data_.find(s.id);
    if (it == data_.end()) throw KeyNotFoundError(s.id);
    detail::assignStrong(it->second, s);
    SS_CHECK_INVARIANTS();
}

bool HybridStorage::erase(int id) {
    auto it = data_.find(id);
    if (it == data_.end()) return false;
    // ORDRE IMPORTANT : on retire d'abord l'observateur, puis le propriétaire.
    // Ainsi, aucun pointeur pendant n'existe dans order_, même un instant.
    order_.erase(id);
    data_.erase(it);
    SS_CHECK_INVARIANTS();
    return true;
}

const Sensor* HybridStorage::get(int id) const {
    auto it = data_.find(id);   // accès O(1) via l'index haché
    return it == data_.end() ? nullptr : &it->second;
}

std::vector<int> HybridStorage::range(int lo, int hi) const {
    std::vector<int> out;
    if (lo > hi) return out;
    // L'index ordonné donne O(log n + k), comme TreeStorage.
    const auto first = order_.lower_bound(lo);
    const auto last  = order_.upper_bound(hi);
    for (auto it = first; it != last; ++it) out.push_back(it->first);
    return out;
}

void HybridStorage::forEachOrdered(SensorVisitor visit) const {
    for (const auto& [id, ptr] : order_) visit(*ptr);   // une indirection en plus
}

void HybridStorage::forEach(SensorVisitor visit) const {
    for (const auto& [id, s] : data_) visit(s);
}

void HybridStorage::clear() noexcept {
    order_.clear();   // observateurs d'abord…
    data_.clear();    // …puis propriétaires
}

bool HybridStorage::validate() const {
    if (data_.size() != order_.size()) return false;                 // (I1)
    for (const auto& [key, ptr] : order_) {                          // (I2)
        auto it = data_.find(key);
        if (it == data_.end()) return false;        // clé orpheline dans order_
        if (ptr != &it->second) return false;       // pointe ailleurs : copie ou pendant
        if (ptr->id != key) return false;           // clé et contenu incohérents
    }
    // (I1) + (I2) ⇒ les deux ensembles de clés sont identiques
    // (même taille, et chaque clé de order_ est dans data_).
    return true;
}

} // namespace storage
