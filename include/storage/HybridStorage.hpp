// =============================================================================
//  HybridStorage.hpp — Deux index sur les MÊMES objets, sans duplication
// =============================================================================
//
//   data_  : std::pmr::unordered_map<int, Sensor>   index PROPRIÉTAIRE (accès O(1))
//   order_ : std::pmr::map<int, Sensor*>            index OBSERVATEUR (ordre)
//
//        order_ (arbre)              data_ (table de hachage)
//        ┌──────────┐              ┌──────────────────────────┐
//        │ 3 ─ ptr ─┼─────────────►│ nœud {3, Sensor#3}       │
//        │ 7 ─ ptr ─┼─────────────►│ nœud {7, Sensor#7}       │
//        └──────────┘              └──────────────────────────┘
//
//  POURQUOI C'EST SÛR : dans un unordered_map, chaque élément vit dans son
//  propre nœud. Un rehash réalloue le tableau de buckets mais NE DÉPLACE PAS
//  les nœuds. Les pointeurs Sensor* de order_ restent donc valides tant que
//  l'élément n'est pas effacé.
//
//  INVARIANTS (vérifiés par validate()) :
//   (I1) data_.size() == order_.size()
//   (I2) pour toute paire (k, p) de order_ : data_ contient k, p == &data_[k]
//        et p->id == k
//
//  Complexités : get O(1) moyen (data_) ; range O(log n + k) (order_) ;
//  put et erase O(1) + O(log n), car il faut maintenir les DEUX index.
//
//  Alternative écartée : unordered_map<int, unique_ptr<Sensor>>. Elle donne
//  aussi des adresses stables, mais ajoute une allocation et une indirection
//  par élément. La stabilité des nœuds de unordered_map suffit.
//
//  Politique copie/déplacement : NON copiable et NON déplaçable (hérité de
//  IStorage). Une copie membre à membre copierait des pointeurs vers les
//  objets de l'ORIGINAL : ils deviendraient pendants à sa destruction.
// =============================================================================
#pragma once

#include "storage/IStorage.hpp"

#include <map>
#include <memory_resource>
#include <unordered_map>

namespace storage {

class HybridStorage final : public IStorage {
public:
    explicit HybridStorage(std::pmr::memory_resource* res = std::pmr::get_default_resource(),
                           std::size_t expectedSize       = 0);

    bool put(const Sensor& s) override;
    void add(const Sensor& s) override;
    void update(const Sensor& s) override;
    bool erase(int id) override;

    [[nodiscard]] const Sensor* get(int id) const override;
    [[nodiscard]] std::vector<int> range(int lo, int hi) const override;
    void forEachOrdered(SensorVisitor visit) const override;
    void forEach(SensorVisitor visit) const override;

    [[nodiscard]] std::size_t size() const noexcept override { return data_.size(); }
    void clear() noexcept override;
    [[nodiscard]] bool validate() const override;
    [[nodiscard]] std::string_view name() const noexcept override { return "hybrid"; }

private:
    /// Insère une clé ABSENTE dans les deux index, avec rollback (garantie forte).
    void insertNew(const Sensor& s);

    // Ordre de déclaration = ordre de construction. La destruction se fait dans
    // l'ordre inverse : order_ (les observateurs) est détruit AVANT data_ (les
    // propriétaires). Aucun pointeur pendant n'existe donc, même transitoirement.
    std::pmr::unordered_map<int, Sensor> data_;
    std::pmr::map<int, Sensor*>          order_;
};

} // namespace storage
