// =============================================================================
//  HashStorage.hpp — Stratégie « hachée » : std::pmr::unordered_map<int, Sensor>
// =============================================================================
//
//  Structure (libstdc++) : un tableau de buckets + des nœuds chaînés, avec un
//  nœud alloué par élément.
//
//  | Opération        | Complexité              | Remarque                          |
//  |------------------|-------------------------|-----------------------------------|
//  | get / erase      | O(1) moyen, O(n) pire   | pire cas = toutes les clés dans   |
//  |                  |                         | le même bucket                    |
//  | put              | O(1) amorti             | un rehash ponctuel coûte O(n)     |
//  | range [lo, hi]   | O(n) + O(k log k)       | aucun ordre : scan complet + tri  |
//  | parcours ordonné | O(n log n)              | copie des pointeurs + tri         |
//
//  Le coût de range et du parcours ordonné est VOULU : il illustre le compromis
//  entre hachage et ordre, que les benchmarks B04 et B05 vont mesurer.
//
//  Invalidations (M04) :
//   * insert sans rehash : rien n'est invalidé ;
//   * insert AVEC rehash : TOUS les itérateurs sont invalidés, mais PAS les
//     pointeurs ni les références vers les éléments (les nœuds ne bougent pas,
//     seul le tableau de buckets est réalloué) ;
//   * erase : seul l'élément supprimé est invalidé ;
//   * clear : tout est invalidé (le tableau de buckets reste alloué).
// =============================================================================
#pragma once

#include "storage/IStorage.hpp"

#include <memory_resource>
#include <unordered_map>

namespace storage {

class HashStorage final : public IStorage {
public:
    /// @param expectedSize  si > 0, reserve() initial : évite les rehash
    ///                      pendant le remplissage (variante mesurée en B01).
    explicit HashStorage(std::pmr::memory_resource* res = std::pmr::get_default_resource(),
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
    void clear() noexcept override { data_.clear(); }
    [[nodiscard]] bool validate() const override;
    [[nodiscard]] std::string_view name() const noexcept override { return "hash"; }

    /// Informations de diagnostic (pour la console et le rapport).
    [[nodiscard]] std::size_t bucketCount() const noexcept { return data_.bucket_count(); }
    [[nodiscard]] float loadFactor() const noexcept { return data_.load_factor(); }

private:
    std::pmr::unordered_map<int, Sensor> data_;
};

} // namespace storage
