// =============================================================================
//  C6 — Exception entre l'insertion dans deux index
// =============================================================================
//  BUG  : un hybride « naïf » insère dans data_, puis dans order_, sans
//         rollback. Si la 2e insertion lève bad_alloc, la clé est présente dans
//         data_ mais absente de order_ : l'invariant est violé. Conséquences :
//         get() la trouve mais range() l'ignore, et un erase() via order_ la
//         laisserait orpheline.
//  Outil: CountingResource::failAfter(1) (panne déterministe) + vérification
//         d'invariant. Ce n'est pas un comportement indéfini : c'est un état
//         INCOHÉRENT, que seuls des tests d'invariant détectent.
//  FIX  : HybridStorage::insertNew() annule l'étape 1 (data_.erase(it), qui
//         ne lève jamais) avant de propager l'exception : GARANTIE FORTE.
// =============================================================================
#include "storage/CountingResource.hpp"
#include "storage/SampleData.hpp"
#include "storage/StorageFactory.hpp"

#include <iostream>
#include <map>
#include <memory_resource>
#include <new>
#include <random>
#include <unordered_map>

using namespace storage;

namespace {
Sensor sample(int id) {
    std::mt19937_64 rng(1);
    return makeSampleSensor(id, rng);
}
} // namespace

#ifdef AUDIT_BUG
namespace {
/// Hybride volontairement INCORRECT : aucune gestion d'échec.
struct NaiveHybrid {
    explicit NaiveHybrid(std::pmr::memory_resource* r) : data(r), order(r) { data.reserve(100); }
    void put(const Sensor& s) {
        auto [it, inserted] = data.try_emplace(s.id, s);   // étape 1 réussit
        (void)inserted;
        order.emplace(s.id, &it->second);                  // étape 2 lève : pas de rollback
    }
    bool consistent() const { return data.size() == order.size(); }
    std::pmr::unordered_map<int, Sensor> data;
    std::pmr::map<int, Sensor*>          order;
};
} // namespace

int main() {
    std::cout << "[C6 BUG] hybride naif sans rollback\n";
    CountingResource res;
    NaiveHybrid h(&res);
    h.put(sample(1));
    res.failAfter(1);   // 1re allocation (nœud de data) OK, 2e (nœud de order) échoue
    try {
        h.put(sample(2));
    } catch (const std::bad_alloc&) {
        std::cout << "  bad_alloc pendant l'insertion dans order\n";
    }
    std::cout << "  data.size() = " << h.data.size() << ", order.size() = " << h.order.size()
              << "  -> " << (h.consistent() ? "coherent" : "INVARIANT VIOLE") << '\n';
    return h.consistent() ? 0 : 1;   // code 1 : incohérence détectée
}
#else
int main() {
    std::cout << "[C6 FIX] HybridStorage avec rollback\n";
    CountingResource res;
    auto st = StorageFactory::create(StorageKind::Hybrid, {.resource = &res, .expectedSize = 100});
    st->put(sample(1));
    res.failAfter(1);
    try {
        st->put(sample(2));
    } catch (const std::bad_alloc&) {
        std::cout << "  bad_alloc pendant l'insertion dans order_ -> rollback\n";
    }
    const bool ok = st->validate() && st->size() == 1 && st->get(2) == nullptr;
    std::cout << "  size() = " << st->size() << ", validate() = " << std::boolalpha
              << st->validate() << ", allocations rendues : " << res.stats().deallocs << '\n'
              << (ok ? "OK\n" : "ECHEC\n");
    return ok ? 0 : 1;
}
#endif
