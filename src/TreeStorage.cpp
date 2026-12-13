// =============================================================================
//  TreeStorage.cpp
// =============================================================================
#include "storage/TreeStorage.hpp"

#include "storage/Errors.hpp"
#include "storage/detail/Common.hpp"

namespace storage {

TreeStorage::TreeStorage(std::pmr::memory_resource* res) : data_(res) {}

bool TreeStorage::put(const Sensor& s) {
    // try_emplace ne construit le Sensor QUE si la clé est absente.
    // Si l'allocation du nœud lève, la map est inchangée (garantie forte).
    auto [it, inserted] = data_.try_emplace(s.id, s);
    if (!inserted) detail::assignStrong(it->second, s);   // remplacement fort
    SS_CHECK_INVARIANTS();
    return inserted;
}

void TreeStorage::add(const Sensor& s) {
    auto [it, inserted] = data_.try_emplace(s.id, s);
    (void)it;
    if (!inserted) throw DuplicateKeyError(s.id);   // rien n'a été modifié
    SS_CHECK_INVARIANTS();
}

void TreeStorage::update(const Sensor& s) {
    auto it = data_.find(s.id);
    if (it == data_.end()) throw KeyNotFoundError(s.id);
    detail::assignStrong(it->second, s);
    SS_CHECK_INVARIANTS();
}

bool TreeStorage::erase(int id) {
    const bool removed = data_.erase(id) > 0;   // n'invalide que l'élément supprimé
    SS_CHECK_INVARIANTS();
    return removed;
}

const Sensor* TreeStorage::get(int id) const {
    auto it = data_.find(id);
    return it == data_.end() ? nullptr : &it->second;   // observateur, voir IStorage.hpp
}

std::vector<int> TreeStorage::range(int lo, int hi) const {
    std::vector<int> out;
    if (lo > hi) return out;                       // intervalle inversé : vide
    // lower_bound(lo) : premier id >= lo ; upper_bound(hi) : premier id > hi.
    // On parcourt seulement les k éléments de l'intervalle : O(log n + k).
    const auto first = data_.lower_bound(lo);
    const auto last  = data_.upper_bound(hi);
    for (auto it = first; it != last; ++it) out.push_back(it->first);
    return out;
}

void TreeStorage::forEachOrdered(SensorVisitor visit) const {
    for (const auto& [id, s] : data_) visit(s);
}

void TreeStorage::forEach(SensorVisitor visit) const {
    forEachOrdered(visit);   // dans un arbre, l'ordre croissant ne coûte rien de plus
}

bool TreeStorage::validate() const {
    // Invariant : la clé de chaque entrée est égale à l'id du capteur stocké.
    for (const auto& [id, s] : data_)
        if (id != s.id) return false;
    return true;
}

} // namespace storage
