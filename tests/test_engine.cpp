// =============================================================================
//  test_engine.cpp — Facade StorageEngine (T06, T07, T08 + F05/F10)
// =============================================================================
#include "TestUtil.hpp"

#include "storage/Errors.hpp"
#include "storage/SampleData.hpp"
#include "storage/StorageEngine.hpp"

#include <cmath>
#include <limits>
#include <random>

using namespace storage;
using testutil::sensor;

class EngineTest : public testing::TestWithParam<StorageKind> {
protected:
    StorageEngine engine{GetParam()};

    /// Jeu connu : 6 capteurs aux attributs maîtrisés.
    void fillKnownSet() {
        engine.add(sensor(1, "speed", true,  "A1",     10.0));
        engine.add(sensor(2, "speed", false, "A1",     20.0));
        engine.add(sensor(3, "flow",  true,  "Centre", 30.0));
        engine.add(sensor(4, "flow",  true,  "A1",     40.0));
        engine.add(sensor(5, "mixed", false, "Port",   50.0));
        engine.add(sensor(6, "speed", true,  "Centre", 60.0));
    }
};

// ---------------------------------------------------------------- T06 --------

TEST_P(EngineTest, T06_FiltrageParTypeEtatLocalisation) {
    fillKnownSet();
    auto ids = [](const std::vector<Sensor>& v) {
        std::vector<int> out;
        for (const auto& s : v) out.push_back(s.id);
        return out;
    };
    EXPECT_EQ(ids(engine.filter({.type = "speed"})), (std::vector<int>{1, 2, 6}));
    EXPECT_EQ(ids(engine.filter({.active = false})), (std::vector<int>{2, 5}));
    EXPECT_EQ(ids(engine.filter({.location = "A1"})), (std::vector<int>{1, 2, 4}));
    // Critères combinés (ET)
    EXPECT_EQ(ids(engine.filter({.type = "speed", .active = true, .location = "Centre"})),
              (std::vector<int>{6}));
    EXPECT_TRUE(engine.filter({.type = "occupancy"}).empty());
    EXPECT_EQ(engine.filter({}).size(), 6u);   // aucun critère : tout
}

TEST_P(EngineTest, T06_Statistiques) {
    fillKnownSet();
    const SensorStats st = engine.stats();
    EXPECT_EQ(st.total, 6u);
    EXPECT_EQ(st.active, 4u);
    EXPECT_EQ(st.inactive, 2u);
    EXPECT_NEAR(st.meanValue, 35.0, 1e-9);                 // (10+20+…+60)/6
    EXPECT_NEAR(st.meanFlow, 1000.0 + 3.5, 1e-9);          // flow = 1000 + id
}

TEST_P(EngineTest, StatistiquesMoteurVideSansDivisionParZero) {
    const SensorStats st = engine.stats();
    EXPECT_EQ(st.total, 0u);
    EXPECT_EQ(st.meanValue, 0.0);
    EXPECT_FALSE(std::isnan(st.meanSpeed));
}

// ---------------------------------------------------------------- T07 --------

TEST_P(EngineTest, T07_ChangementDeStrategieSansPerte) {
    std::mt19937_64 rng(7);
    for (int id = 1; id <= 2000; ++id) engine.add(makeSampleSensor(id * 3, rng));
    const std::vector<Sensor> before = engine.allOrdered();

    // Cycle complet en partant de la stratégie du paramètre.
    for (StorageKind k : {StorageKind::Tree, StorageKind::Hash, StorageKind::Hybrid,
                          StorageKind::Tree, GetParam()}) {
        engine.switchStrategy(k);
        EXPECT_EQ(engine.kind(), k);
        EXPECT_TRUE(engine.validate());
        ASSERT_EQ(engine.allOrdered(), before);   // même contenu, même ordre
    }
}

TEST_P(EngineTest, T07_ChangementVersLaMemeStrategieNeFaitRien) {
    engine.add(sensor(1));
    engine.switchStrategy(GetParam());
    EXPECT_EQ(engine.size(), 1u);
}

// ---------------------------------------------------------------- T08 --------

TEST_P(EngineTest, T08_DonneesInvalidesRefuseesRienNInsere) {
    engine.add(sensor(1));
    const auto nan = std::numeric_limits<double>::quiet_NaN();

    Sensor bad = sensor(2); bad.speed = nan;       EXPECT_THROW(engine.add(bad), InvalidSensorError);
    bad = sensor(3); bad.occupancy = 150.0;        EXPECT_THROW(engine.add(bad), InvalidSensorError);
    bad = sensor(4); bad.name = "";                EXPECT_THROW(engine.put(bad), InvalidSensorError);
    bad = sensor(0);                               EXPECT_THROW(engine.add(bad), InvalidSensorError);
    bad = sensor(-7);                              EXPECT_THROW(engine.add(bad), InvalidSensorError);
    bad = sensor(5); bad.type = "temperature";     EXPECT_THROW(engine.add(bad), InvalidSensorError);

    EXPECT_EQ(engine.size(), 1u);                  // seul le capteur valide est présent
    EXPECT_TRUE(engine.validate());
}

TEST_P(EngineTest, T08_PutInvalideNEcrasePasLExistant) {
    engine.add(sensor(1, "speed"));
    Sensor bad = sensor(1, "flow");
    bad.flow   = -5.0;
    EXPECT_THROW(engine.put(bad), InvalidSensorError);
    EXPECT_EQ(engine.find(1)->type, "speed");
}

TEST_P(EngineTest, T08_PatchInvalideLaisseLeCapteurIntact) {
    engine.add(sensor(1));
    const Sensor before = *engine.find(1);
    SensorPatch p;
    p.speed     = 42.0;     // valide…
    p.occupancy = 500.0;    // …mais celui-ci ne l'est pas : TOUT le patch est refusé
    EXPECT_THROW(engine.update(1, p), InvalidSensorError);
    EXPECT_EQ(*engine.find(1), before);   // garantie forte : rien d'appliqué
}

TEST_P(EngineTest, T08_UpdateEtDoublonsViaLaFacade) {
    engine.add(sensor(1));
    EXPECT_THROW(engine.add(sensor(1)), DuplicateKeyError);
    EXPECT_THROW(engine.update(99, SensorPatch{}), KeyNotFoundError);
    SensorPatch p;
    p.active = false;
    engine.update(1, p);
    EXPECT_FALSE(engine.find(1)->active);
}

// ------------------------------------------------------- F02, F05, F07, F10 ---

TEST_P(EngineTest, FindRenvoieUneCopieIndependante) {
    engine.add(sensor(1));
    std::optional<Sensor> copy = engine.find(1);
    engine.remove(1);                   // l'original est détruit…
    ASSERT_TRUE(copy.has_value());
    EXPECT_EQ(copy->id, 1);             // …la copie reste valide (pas de pointeur pendant)
    EXPECT_FALSE(engine.find(1).has_value());
}

TEST_P(EngineTest, RangeEtAfficherTout) {
    fillKnownSet();
    EXPECT_EQ(engine.range(2, 4).size(), 3u);
    EXPECT_TRUE(engine.range(4, 2).empty());
    EXPECT_EQ(engine.all().size(), 6u);
    EXPECT_EQ(engine.allOrdered().front().id, 1);
    EXPECT_EQ(engine.allOrdered().back().id, 6);
}

TEST_P(EngineTest, ResetVideEtGardeLaStrategie) {
    fillKnownSet();
    engine.reset();
    EXPECT_EQ(engine.size(), 0u);
    EXPECT_EQ(engine.kind(), GetParam());
    engine.add(sensor(1));
    EXPECT_EQ(engine.size(), 1u);
}

INSTANTIATE_TEST_SUITE_P(Strategies, EngineTest, ALL_STORAGE_KINDS, testutil::kindName);
