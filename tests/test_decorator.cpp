// =============================================================================
//  test_decorator.cpp — InstrumentedStorage (Decorator)
// =============================================================================
#include "TestUtil.hpp"

#include "storage/Errors.hpp"
#include "storage/InstrumentedStorage.hpp"
#include "storage/StorageEngine.hpp"
#include "storage/StorageFactory.hpp"

#include <random>

using namespace storage;
using testutil::sensor;

class DecoratorTest : public testing::TestWithParam<StorageKind> {
protected:
    std::unique_ptr<IStorage> st = StorageFactory::create(GetParam(), {.instrumented = true});
    const InstrumentedStorage& inst() const { return dynamic_cast<const InstrumentedStorage&>(*st); }
};

TEST_P(DecoratorTest, EstTransparent) {
    EXPECT_EQ(st->name(), toString(GetParam()));   // même nom que la stratégie
    EXPECT_EQ(inst().inner().name(), toString(GetParam()));
}

TEST_P(DecoratorTest, CompteLesOperations) {
    st->put(sensor(1));      // insertion
    st->put(sensor(1));      // remplacement
    st->add(sensor(2));
    (void)st->get(1);        // trouvé
    (void)st->get(99);       // absent
    st->erase(2);            // supprimé
    st->erase(2);            // déjà absent
    (void)st->range(0, 10);
    st->forEach([](const Sensor&) {});
    st->forEachOrdered([](const Sensor&) {});

    const StorageMetrics& m = inst().metrics();
    EXPECT_EQ(m.put.calls, 2u);
    EXPECT_EQ(m.putInserts, 1u);
    EXPECT_EQ(m.putReplaces, 1u);
    EXPECT_EQ(m.add.calls, 1u);
    EXPECT_EQ(m.get.calls, 2u);
    EXPECT_EQ(m.getHits, 1u);
    EXPECT_EQ(m.getMisses, 1u);
    EXPECT_EQ(m.erase.calls, 2u);
    EXPECT_EQ(m.eraseHits, 1u);
    EXPECT_EQ(m.range.calls, 1u);
    EXPECT_EQ(m.forEach.calls, 1u);
    EXPECT_EQ(m.forEachOrdered.calls, 1u);
    EXPECT_LE(m.put.maxNs, m.put.totalNs);            // le max est inclus dans le total
}

TEST_P(DecoratorTest, CompteLesErreursEtPropageLesExceptions) {
    st->add(sensor(1));
    EXPECT_THROW(st->add(sensor(1)), DuplicateKeyError);       // propagée telle quelle
    EXPECT_THROW(st->update(sensor(42)), KeyNotFoundError);
    EXPECT_EQ(inst().metrics().add.calls, 2u);
    EXPECT_EQ(inst().metrics().add.errors, 1u);                // compté par le timer RAII
    EXPECT_EQ(inst().metrics().update.errors, 1u);
    EXPECT_EQ(st->size(), 1u);
}

TEST_P(DecoratorTest, MemesResultatsQueSansDecorator) {
    auto plain = StorageFactory::create(GetParam());
    std::mt19937_64 rng(99);
    std::uniform_int_distribution<int> key(1, 200), op(0, 2);
    for (int i = 0; i < 3000; ++i) {
        const int k = key(rng);
        switch (op(rng)) {
            case 0: EXPECT_EQ(st->put(sensor(k)), plain->put(sensor(k))); break;
            case 1: EXPECT_EQ(st->erase(k), plain->erase(k)); break;
            default: EXPECT_EQ(st->get(k) != nullptr, plain->get(k) != nullptr);
        }
    }
    EXPECT_EQ(st->range(1, 200), plain->range(1, 200));
    EXPECT_TRUE(st->validate());
}

TEST_P(DecoratorTest, ResetMetrics) {
    st->put(sensor(1));
    const_cast<InstrumentedStorage&>(inst()).resetMetrics();
    EXPECT_EQ(inst().metrics().put.calls, 0u);
    EXPECT_EQ(st->size(), 1u);   // les données ne sont pas touchées
}

TEST_P(DecoratorTest, ViaLaFacadeEtApresMigration) {
    StorageEngine engine(GetParam(), {.instrumented = true});
    engine.add(sensor(1));
    ASSERT_NE(engine.instrumentation(), nullptr);
    EXPECT_EQ(engine.instrumentation()->metrics().add.calls, 1u);
    // La migration reprend les options : la nouvelle stratégie est aussi instrumentée.
    engine.switchStrategy(GetParam() == StorageKind::Hash ? StorageKind::Tree : StorageKind::Hash);
    EXPECT_NE(engine.instrumentation(), nullptr);
    EXPECT_EQ(engine.size(), 1u);

    StorageEngine plainEngine(GetParam());
    EXPECT_EQ(plainEngine.instrumentation(), nullptr);
}

INSTANTIATE_TEST_SUITE_P(Strategies, DecoratorTest, ALL_STORAGE_KINDS, testutil::kindName);
