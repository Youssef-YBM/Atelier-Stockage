// =============================================================================
//  TreeStorage.hpp — Stratégie « ordonnée » : std::pmr::map<int, Sensor>
// =============================================================================
//
//  Structure : arbre rouge-noir (un nœud alloué par élément).
//
//  | Opération        | Complexité      | Remarque                                  |
//  |------------------|-----------------|-------------------------------------------|
//  | get / put / erase| O(log n)        | ~log2(n) sauts de pointeurs (cache misses)|
//  | range [lo, hi]   | O(log n + k)    | lower_bound + parcours de k éléments      |
//  | parcours ordonné | O(n)            | l'ordre est natif                         |
//
//  Invalidations (M04) :
//   * insert : n'invalide AUCUN itérateur, pointeur ou référence ;
//   * erase  : invalide seulement l'élément supprimé ;
//   * clear / destruction : tout est invalidé.
//
//  Mémoire (pmr) : les nœuds de l'arbre sont alloués via la memory_resource
//  passée au constructeur. Les std::string internes de Sensor utilisent
//  l'allocateur global (hors SSO, c'est-à-dire au-delà de 15 caractères).
// =============================================================================
#pragma once

#include "storage/IStorage.hpp"

#include <map>
#include <memory_resource>

namespace storage {

class TreeStorage final : public IStorage {
public:
    explicit TreeStorage(std::pmr::memory_resource* res = std::pmr::get_default_resource());

    bool put(const Sensor& s) override;
    void add(const Sensor& s) override;
    void update(const Sensor& s) override;
    bool erase(int id) override;

    [[nodiscard]] const Sensor* get(int id) const override;
    [[nodiscard]] std::vector<int> range(int lo, int hi) const override;
    void forEachOrdered(SensorVisitor visit) const override;
    void forEach(SensorVisitor visit) const override;   // = forEachOrdered (ordre gratuit)

    [[nodiscard]] std::size_t size() const noexcept override { return data_.size(); }
    void clear() noexcept override { data_.clear(); }
    [[nodiscard]] bool validate() const override;
    [[nodiscard]] std::string_view name() const noexcept override { return "tree"; }

private:
    std::pmr::map<int, Sensor> data_;
};

} // namespace storage
