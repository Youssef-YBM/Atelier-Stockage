// =============================================================================
//  test_pmr.cpp — CountingResource, niveaux de mesure, libération (M08)
// =============================================================================
#include "TestUtil.hpp"

#include "storage/CountingResource.hpp"
#include "storage/StorageEngine.hpp"
#include "storage/StorageFactory.hpp"

#include <map>
#include <memory_resource>

using namespace storage;
using testutil::sensor;

// ------------------------------------------------- CountingResource seule ----

TEST(CountingResource, CompteAllocationsEtOctets) {
    CountingResource res;
    void* a = res.allocate(100, 8);
    void* b = res.allocate(50, 8);
    EXPECT_EQ(res.stats().allocs, 2u);
    EXPECT_EQ(res.stats().bytesLive, 150u);
    res.deallocate(a, 100, 8);
    EXPECT_EQ(res.stats().bytesLive, 50u);
    EXPECT_EQ(res.stats().peakLive, 150u);
    res.deallocate(b, 50, 8);
    EXPECT_EQ(res.stats().deallocs, 2u);
    EXPECT_EQ(res.stats().bytesLive, 0u);
    EXPECT_EQ(res.stats().bytesTotal, 150u);    // cumul : jamais décrémenté
}

TEST(CountingResource, FailAfterEstAUnCoup) {
    CountingResource res;
    res.failAfter(1);
    void* p = res.allocate(8, 8);                        // 1re : OK
    EXPECT_THROW((void)res.allocate(8, 8), std::bad_alloc);    // 2e : échec
    EXPECT_FALSE(res.armed());                           // désarmée automatiquement
    void* q = res.allocate(8, 8);                        // 3e : OK
    res.deallocate(p, 8, 8);
    res.deallocate(q, 8, 8);
    EXPECT_EQ(res.stats().injected, 1u);
    EXPECT_EQ(res.stats().bytesLive, 0u);                // l'échec n'a rien alloué
}

// --------------------------------------------- Allocations par stratégie ----

TEST(PmrStrategies, TreeAlloueExactementUnNoeudParElement) {
    CountingResource res;
    auto st = StorageFactory::create(StorageKind::Tree, {.resource = &res});
    for (int id = 1; id <= 1000; ++id) st->add(sensor(id));
    EXPECT_EQ(res.stats().allocs, 1000u);
}

TEST(PmrStrategies, HashAlloueNoeudsPlusTableauDeBuckets) {
    CountingResource res;
    auto st = StorageFactory::create(StorageKind::Hash, {.resource = &res});
    for (int id = 1; id <= 1000; ++id) st->add(sensor(id));
    EXPECT_GT(res.stats().allocs, 1000u);   // + réallocations du tableau (rehash)
}

TEST(PmrStrategies, HashAvecReserveEviteLesRehash) {
    CountingResource withRes, withoutRes;
    {
        auto a = StorageFactory::create(StorageKind::Hash, {.resource = &withoutRes});
        auto b = StorageFactory::create(StorageKind::Hash, {.resource = &withRes, .expectedSize = 1000});
        for (int id = 1; id <= 1000; ++id) { a->add(sensor(id)); b->add(sensor(id)); }
    }
    EXPECT_EQ(withRes.stats().allocs, 1000u + 1u);   // 1000 nœuds + 1 seul tableau
    EXPECT_GT(withoutRes.stats().allocs, withRes.stats().allocs);
}

TEST(PmrStrategies, HybridAlloueAuMoinsDeuxNoeudsParElement) {
    CountingResource res;
    auto st = StorageFactory::create(StorageKind::Hybrid, {.resource = &res});
    for (int id = 1; id <= 1000; ++id) st->add(sensor(id));
    EXPECT_GE(res.stats().allocs, 2000u);   // un nœud par index (coût du double index)
}

// ------------------------------------------------------ Libération (M08) ----

class PmrRelease : public testing::TestWithParam<StorageKind> {};

TEST_P(PmrRelease, DestructionRendToutLaMemoire) {
    CountingResource res;
    {
        auto st = StorageFactory::create(GetParam(), {.resource = &res});
        for (int id = 1; id <= 5000; ++id) st->add(sensor(id));
        for (int id = 1; id <= 5000; id += 3) st->erase(id);
        EXPECT_GT(res.stats().bytesLive, 0u);
    }
    EXPECT_EQ(res.stats().bytesLive, 0u);
    EXPECT_EQ(res.stats().allocs, res.stats().deallocs);   // chaque allocation est rendue
}

TEST_P(PmrRelease, ResetDuMoteurLibereAutantQuUnMoteurNeuf) {
    CountingResource res;
    StorageEngine engine(GetParam(), {.resource = &res});
    const std::size_t emptyFootprint = res.stats().bytesLive;   // moteur neuf
    for (int id = 1; id <= 5000; ++id) engine.add(sensor(id));
    engine.reset();                                             // F10
    EXPECT_EQ(res.stats().bytesLive, emptyFootprint);
}

INSTANTIATE_TEST_SUITE_P(Strategies, PmrRelease, ALL_STORAGE_KINDS, testutil::kindName);

TEST(PmrRelease, ClearDUnUnorderedMapGardeSonTableauDeBuckets) {
    // Justifie l'implémentation de reset() : clear() ne suffit pas à
    // « libérer les ressources » d'une table de hachage.
    CountingResource res;
    auto st = StorageFactory::create(StorageKind::Hash, {.resource = &res});
    for (int id = 1; id <= 5000; ++id) st->add(sensor(id));
    st->clear();
    EXPECT_EQ(st->size(), 0u);
    EXPECT_GT(res.stats().bytesLive, 0u);   // les buckets sont toujours alloués
}

// ------------------------------------------- Niveaux de mesure (a) et (b) ----

TEST(PmrLevels, DevantOuDerriereLePool) {
    constexpr int N = 10'000;

    // (a) DEVANT le pool : on voit les demandes du conteneur.
    std::size_t containerRequests = 0;
    {
        std::pmr::unsynchronized_pool_resource pool;     // déclaré AVANT (C5)
        CountingResource front(&pool);
        std::pmr::map<int, int> m(&front);
        for (int i = 0; i < N; ++i) m.emplace(i, i);
        containerRequests = front.stats().allocs;
    }

    // (b) DERRIÈRE le pool : on voit ce que le pool demande au système.
    std::size_t upstreamRequests = 0;
    {
        CountingResource back;                            // déclaré AVANT le pool
        std::pmr::unsynchronized_pool_resource pool(&back);
        std::pmr::map<int, int> m(&pool);
        for (int i = 0; i < N; ++i) m.emplace(i, i);
        upstreamRequests = back.stats().allocs;
    }

    EXPECT_EQ(containerRequests, static_cast<std::size_t>(N));   // 1 nœud = 1 demande
    EXPECT_LT(upstreamRequests * 20, containerRequests);         // le pool regroupe en gros blocs
}
