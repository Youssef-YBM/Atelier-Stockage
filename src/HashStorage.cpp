// =============================================================================
//  HashStorage.cpp
// =============================================================================
#include "storage/HashStorage.hpp"

#include "storage/Errors.hpp"
#include "storage/detail/Common.hpp"

#include <algorithm>

namespace storage {

HashStorage::HashStorage(std::pmr::memory_resource* res, std::size_t expectedSize)
    : data_(res) {
    if (expectedSize > 0) data_.reserve(expectedSize);
}

bool HashStorage::put(const Sensor& s) {
    // Pour un seul élément, try_emplace a la garantie forte : si le rehash ou
    // l'allocation du nœud lève, la table est inchangée.
    auto [it, inserted] = data_.try_emplace(s.id, s);
    if (!inserted) detail::assignStrong(it->second, s);
    SS_CHECK_INVARIANTS();
    return inserted;
}

void HashStorage::add(const Sensor& s) {
    auto [it, inserted] = data_.try_emplace(s.id, s);
    (void)it;
    if (!inserted) throw DuplicateKeyError(s.id);
    SS_CHECK_INVARIANTS();
}

void HashStorage::update(const Sensor& s) {
    auto it = data_.find(s.id);
    if (it == data_.end()) throw KeyNotFoundError(s.id);
    detail::assignStrong(it->second, s);
    SS_CHECK_INVARIANTS();
}

bool HashStorage::erase(int id) {
    const bool removed = data_.erase(id) > 0;
    SS_CHECK_INVARIANTS();
    return removed;
}

const Sensor* HashStorage::get(int id) const {
    auto it = data_.find(id);
    return it == data_.end() ? nullptr : &it->second;
}

std::vector<int> HashStorage::range(int lo, int hi) const {
    std::vector<int> out;
    if (lo > hi) return out;
    // Sans ordre, il faut examiner TOUTES les clés : O(n), même si k est petit.
    for (const auto& [id, s] : data_)
        if (id >= lo && id <= hi) out.push_back(id);
    std::sort(out.begin(), out.end());   // le contrat exige des ids croissants
    return out;
}

void HashStorage::forEachOrdered(SensorVisitor visit) const {
    // On trie des POINTEURS (8 octets) plutôt que des copies de Sensor.
    // Ces pointeurs restent valides pendant tout le parcours, car le visiteur
    // est en lecture seule et ne peut pas modifier la table.
    std::vector<const Sensor*> ptrs;
    ptrs.reserve(data_.size());
    for (const auto& [id, s] : data_) ptrs.push_back(&s);
    std::sort(ptrs.begin(), ptrs.end(),
              [](const Sensor* a, const Sensor* b) { return a->id < b->id; });
    for (const Sensor* p : ptrs) visit(*p);
}

void HashStorage::forEach(SensorVisitor visit) const {
    for (const auto& [id, s] : data_) visit(s);   // ordre des buckets, non spécifié
}

bool HashStorage::validate() const {
    for (const auto& [id, s] : data_)
        if (id != s.id) return false;
    return true;
}

} // namespace storage
