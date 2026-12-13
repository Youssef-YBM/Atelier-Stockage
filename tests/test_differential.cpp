// =============================================================================
//  test_differential.cpp — Test DIFFÉRENTIEL contre un std::map de référence
// =============================================================================
//
//  Principe : on applique la même séquence aléatoire d'opérations (graine fixe)
//  à la stratégie testée ET à un std::map<int, Sensor> qui sert de référence
//  (« oracle »). Après chaque opération :
//    * les résultats renvoyés doivent être identiques ;
//    * validate() doit rester vrai (invariants de HybridStorage) ;
//  et à la fin, le contenu complet doit être identique.
//
//  Ce test trouve des bugs qu'aucun test écrit à la main n'aurait prévus.
// =============================================================================
#include "TestUtil.hpp"

#include "storage/Errors.hpp"
#include "storage/StorageFactory.hpp"

#include <map>
#include <random>

using namespace storage;
using testutil::sensor;

class Differential : public testing::TestWithParam<StorageKind> {};

TEST_P(Differential, DixMilleOperationsAleatoires) {
    auto st = StorageFactory::create(GetParam());
    std::map<int, Sensor> ref;
    std::mt19937_64 rng(12345);                       // graine fixe : reproductible
    std::uniform_int_distribution<int> key(1, 500);   // petit domaine : beaucoup de collisions
    std::uniform_int_distribution<int> op(0, 99);

    for (int step = 0; step < 10'000; ++step) {
        const int k = key(rng);
        const int o = op(rng);
        SCOPED_TRACE("etape " + std::to_string(step) + ", cle " + std::to_string(k));

        if (o < 30) {                                   // put
            Sensor s = sensor(k, "speed", true, "A1", static_cast<double>(step % 300));
            const bool expectedInsert = !ref.contains(k);
            ref[k] = s;
            EXPECT_EQ(st->put(s), expectedInsert);
        } else if (o < 45) {                            // add
            if (ref.contains(k)) {
                EXPECT_THROW(st->add(sensor(k)), DuplicateKeyError);
            } else {
                ref[k] = sensor(k);
                st->add(sensor(k));
            }
        } else if (o < 60) {                            // update
            Sensor s = sensor(k, "flow", false);
            if (ref.contains(k)) { ref[k] = s; st->update(s); }
            else EXPECT_THROW(st->update(s), KeyNotFoundError);
        } else if (o < 80) {                            // erase
            EXPECT_EQ(st->erase(k), ref.erase(k) > 0);
        } else if (o < 95) {                            // get
            const Sensor* p = st->get(k);
            auto it = ref.find(k);
            if (it == ref.end()) EXPECT_EQ(p, nullptr);
            else { ASSERT_NE(p, nullptr); EXPECT_EQ(*p, it->second); }
        } else {                                        // range
            const int lo = k, hi = k + 50;
            std::vector<int> expected;
            for (auto it = ref.lower_bound(lo); it != ref.end() && it->first <= hi; ++it)
                expected.push_back(it->first);
            EXPECT_EQ(st->range(lo, hi), expected);
        }

        ASSERT_EQ(st->size(), ref.size());
        ASSERT_TRUE(st->validate());
    }

    // Contenu final identique, dans le même ordre.
    std::vector<Sensor> got;
    st->forEachOrdered([&](const Sensor& s) { got.push_back(s); });
    ASSERT_EQ(got.size(), ref.size());
    std::size_t i = 0;
    for (const auto& [k, s] : ref) EXPECT_EQ(got[i++], s);
}

INSTANTIATE_TEST_SUITE_P(Strategies, Differential, ALL_STORAGE_KINDS, testutil::kindName);
