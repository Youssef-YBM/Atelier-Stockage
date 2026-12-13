// =============================================================================
//  test_faults.cpp — Injection de bad_alloc : garantie forte et rollback
//  (M07, C6, T08 ; « tester la cohérence après injection d'exceptions »)
// =============================================================================
//
//  Méthode : CountingResource::failAfter(n) fait échouer la (n+1)-ième
//  allocation. En faisant varier n de 0 à N, on fait échouer CHAQUE allocation
//  possible d'une opération, l'une après l'autre. Après chaque échec, on vérifie :
//    * validate() == true    (invariants intacts) ;
//    * size() inchangée, l'élément n'est pas visible (rien de partiel) ;
//    * aucune fuite : à la destruction, bytesLive revient à 0.
// =============================================================================
#include "TestUtil.hpp"

#include "storage/CountingResource.hpp"
#include "storage/StorageEngine.hpp"
#include "storage/StorageFactory.hpp"

#include <map>
#include <new>
#include <random>

using namespace storage;
using testutil::sensor;

class FaultInjection : public testing::TestWithParam<StorageKind> {};

// -----------------------------------------------------------------------------
TEST_P(FaultInjection, PutEchoueAChaqueAllocationPossible) {
    int failures = 0, successes = 0;
    for (std::size_t n = 0; n < 12; ++n) {
        SCOPED_TRACE("failAfter(" + std::to_string(n) + ")");
        CountingResource res;
        {
            auto st = StorageFactory::create(GetParam(), {.resource = &res});
            for (int id = 1; id <= 64; ++id) st->add(sensor(id));
            const std::size_t before = st->size();

            res.failAfter(n);
            bool threw = false;
            try {
                st->put(sensor(1000));
            } catch (const std::bad_alloc&) {
                threw = true;
            }
            res.disarm();

            ASSERT_TRUE(st->validate());
            if (threw) {
                ++failures;
                EXPECT_EQ(st->size(), before);         // rien n'a été inséré…
                EXPECT_EQ(st->get(1000), nullptr);     // …ni dans un index, ni dans l'autre
                EXPECT_EQ(st->range(1000, 1000).size(), 0u);
            } else {
                ++successes;
                EXPECT_EQ(st->size(), before + 1);
                EXPECT_NE(st->get(1000), nullptr);
            }
            // Le stockage reste utilisable après l'échec.
            st->put(sensor(2000));
            EXPECT_TRUE(st->validate());
        }   // destruction du stockage
        EXPECT_EQ(res.stats().bytesLive, 0u) << "fuite memoire apres echec";
    }
    EXPECT_GT(failures, 0);    // on a bien provoqué des échecs…
    EXPECT_GT(successes, 0);   // …et atteint le cas où tout réussit
}

// -----------------------------------------------------------------------------
//  Cas d'audit C6, version CORRIGÉE : échec ENTRE les deux index de l'hybride.
// -----------------------------------------------------------------------------
TEST(FaultInjectionHybrid, EchecSurLeSecondIndexDeclencheLeRollback) {
    CountingResource res;
    // reserve(1000) : aucun rehash pendant le test, donc la séquence
    // d'allocations de put() est connue :
    //   n°1 = nœud de data_ (unordered_map)   n°2 = nœud de order_ (map)
    auto st = StorageFactory::create(StorageKind::Hybrid, {.resource = &res, .expectedSize = 1000});
    for (int id = 1; id <= 10; ++id) st->add(sensor(id));

    const AllocStats before = res.stats();
    res.failAfter(1);                                   // la 2e allocation échoue
    EXPECT_THROW(st->put(sensor(500)), std::bad_alloc);

    const AllocStats after = res.stats();
    EXPECT_EQ(after.injected, before.injected + 1);
    EXPECT_EQ(after.allocs, before.allocs + 1);         // 1 nœud alloué (data_)…
    EXPECT_EQ(after.deallocs, before.deallocs + 1);     // …puis rendu par le rollback
    EXPECT_EQ(after.bytesLive, before.bytesLive);       // retour exact à l'état initial
    EXPECT_EQ(st->size(), 10u);
    EXPECT_TRUE(st->validate());
}

// -----------------------------------------------------------------------------
//  Migration de stratégie interrompue : l'ancien moteur doit rester intact.
// -----------------------------------------------------------------------------
TEST_P(FaultInjection, MigrationInterrompueGardeLAncienMoteur) {
    CountingResource res;
    StorageEngine engine(GetParam(), {.resource = &res});
    for (int id = 1; id <= 500; ++id) engine.add(sensor(id));
    const std::vector<Sensor> before = engine.allOrdered();

    for (StorageKind target : {StorageKind::Tree, StorageKind::Hash, StorageKind::Hybrid}) {
        if (target == GetParam()) continue;
        for (std::size_t n : {0u, 1u, 100u, 499u}) {
            res.failAfter(n);
            EXPECT_THROW(engine.switchStrategy(target), std::bad_alloc);
            res.disarm();
            EXPECT_EQ(engine.kind(), GetParam());            // pas de changement
            ASSERT_EQ(engine.allOrdered(), before);          // contenu intact
            EXPECT_TRUE(engine.validate());
        }
    }
    // Après les échecs, une migration normale réussit toujours.
    engine.switchStrategy(GetParam() == StorageKind::Tree ? StorageKind::Hybrid : StorageKind::Tree);
    EXPECT_EQ(engine.allOrdered(), before);
}

// -----------------------------------------------------------------------------
//  Test différentiel AVEC pannes aléatoires : on ne met à jour la référence
//  que si l'opération a réussi.
// -----------------------------------------------------------------------------
TEST_P(FaultInjection, OperationsAleatoiresAvecPannes) {
    CountingResource res;
    auto st = StorageFactory::create(GetParam(), {.resource = &res});
    std::map<int, Sensor> ref;
    std::mt19937_64 rng(2024);
    std::uniform_int_distribution<int> key(1, 300), op(0, 9), fail(0, 4);
    std::bernoulli_distribution armIt(0.25);
    int injected = 0;

    for (int step = 0; step < 5000; ++step) {
        const int k = key(rng);
        if (armIt(rng)) res.failAfter(static_cast<std::size_t>(fail(rng)));
        try {
            if (op(rng) < 6) {
                st->put(sensor(k));
                ref[k] = sensor(k);            // atteint seulement si put a réussi
            } else {
                EXPECT_EQ(st->erase(k), ref.erase(k) > 0);
            }
        } catch (const std::bad_alloc&) {
            ++injected;                        // échec : la référence n'est pas modifiée
        }
        res.disarm();
        ASSERT_TRUE(st->validate()) << "etape " << step;
        ASSERT_EQ(st->size(), ref.size()) << "etape " << step;
    }
    EXPECT_GT(injected, 0);
    for (const auto& [k, s] : ref) ASSERT_NE(st->get(k), nullptr);
}

INSTANTIATE_TEST_SUITE_P(Strategies, FaultInjection, ALL_STORAGE_KINDS, testutil::kindName);
