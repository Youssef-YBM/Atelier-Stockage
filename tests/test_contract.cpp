// =============================================================================
//  test_contract.cpp — Contrat IStorage, vérifié sur les 3 stratégies
//  (T01, T02, T03, T04, T05 + stockage vide + ordre + invalidation/stabilité)
// =============================================================================
#include "TestUtil.hpp"

#include "storage/Errors.hpp"
#include "storage/StorageFactory.hpp"

#include <limits>
#include <vector>

using namespace storage;
using testutil::sensor;

class StorageContract : public testing::TestWithParam<StorageKind> {
protected:
    std::unique_ptr<IStorage> st = StorageFactory::create(GetParam());
};

// ---------------------------------------------------------------- vide -------

TEST_P(StorageContract, StockageVide) {
    EXPECT_EQ(st->size(), 0u);
    EXPECT_TRUE(st->empty());
    EXPECT_EQ(st->get(1), nullptr);
    EXPECT_TRUE(st->range(0, 1000).empty());
    EXPECT_FALSE(st->erase(1));
    EXPECT_TRUE(st->validate());
    int visits = 0;
    st->forEachOrdered([&](const Sensor&) { ++visits; });
    st->forEach([&](const Sensor&) { ++visits; });
    EXPECT_EQ(visits, 0);
}

// ---------------------------------------------------------------- T01 --------

TEST_P(StorageContract, T01_InsertionEtRecherche) {
    const Sensor s = sensor(10);
    EXPECT_TRUE(st->put(s));                 // insertion : true
    ASSERT_NE(st->get(10), nullptr);
    EXPECT_EQ(*st->get(10), s);              // objet égal à celui inséré
    EXPECT_EQ(st->size(), 1u);
    st->add(sensor(11));
    EXPECT_EQ(st->size(), 2u);
    EXPECT_TRUE(st->validate());
}

// ---------------------------------------------------------------- T02 --------

TEST_P(StorageContract, T02_DoublonAddLeveEtNeModifieRien) {
    st->add(sensor(5, "speed"));
    EXPECT_THROW(st->add(sensor(5, "flow")), DuplicateKeyError);
    EXPECT_EQ(st->size(), 1u);
    EXPECT_EQ(st->get(5)->type, "speed");    // l'original n'a pas été écrasé
    EXPECT_TRUE(st->validate());
}

TEST_P(StorageContract, T02_DoublonPutRemplaceEtRenvoieFalse) {
    st->put(sensor(5, "speed"));
    EXPECT_FALSE(st->put(sensor(5, "flow")));   // remplacement : false
    EXPECT_EQ(st->size(), 1u);
    EXPECT_EQ(st->get(5)->type, "flow");
    EXPECT_TRUE(st->validate());
}

// ---------------------------------------------------------------- T03 --------

TEST_P(StorageContract, T03_ModificationEtSuppression) {
    st->add(sensor(1));
    st->add(sensor(2));
    Sensor changed = sensor(1);
    changed.speed  = 99.0;
    changed.active = false;
    st->update(changed);
    EXPECT_EQ(st->get(1)->speed, 99.0);
    EXPECT_FALSE(st->get(1)->active);

    EXPECT_TRUE(st->erase(1));
    EXPECT_EQ(st->get(1), nullptr);
    EXPECT_EQ(st->size(), 1u);
    EXPECT_NE(st->get(2), nullptr);          // l'autre élément n'est pas touché
    EXPECT_TRUE(st->validate());
}

// ---------------------------------------------------------------- T04 --------

TEST_P(StorageContract, T04_CleInexistante) {
    st->add(sensor(1));
    EXPECT_EQ(st->get(404), nullptr);
    EXPECT_THROW(st->update(sensor(404)), KeyNotFoundError);
    EXPECT_FALSE(st->erase(404));
    EXPECT_EQ(st->size(), 1u);
    EXPECT_TRUE(st->validate());
}

// ---------------------------------------------------------------- T05 --------

TEST_P(StorageContract, T05_IntervalleBornesInclusivesEtTri) {
    for (int id : {50, 10, 30, 20, 40}) st->add(sensor(id));
    EXPECT_EQ(st->range(20, 40), (std::vector<int>{20, 30, 40}));   // bornes incluses
    EXPECT_EQ(st->range(0, 100), (std::vector<int>{10, 20, 30, 40, 50}));
    EXPECT_EQ(st->range(30, 30), (std::vector<int>{30}));          // intervalle d'un point
    EXPECT_EQ(st->range(21, 29), (std::vector<int>{}));            // aucun id dedans
}

TEST_P(StorageContract, T05_IntervalleVideInverseOuHorsBornes) {
    for (int id : {10, 20, 30}) st->add(sensor(id));
    EXPECT_TRUE(st->range(50, 10).empty());      // inversé
    EXPECT_TRUE(st->range(100, 200).empty());    // au-dessus
    EXPECT_TRUE(st->range(-10, 5).empty());      // en dessous
}

TEST_P(StorageContract, T05_IntervalleAuxLimitesDeInt) {
    st->add(sensor(1));
    st->add(sensor(std::numeric_limits<int>::max()));
    EXPECT_EQ(st->range(std::numeric_limits<int>::min(), std::numeric_limits<int>::max()).size(), 2u);
}

// --------------------------------------------------------------- Parcours ----

TEST_P(StorageContract, ParcoursOrdonneCroissant) {
    for (int id : {7, 3, 9, 1, 5}) st->add(sensor(id));
    std::vector<int> seen;
    st->forEachOrdered([&](const Sensor& s) { seen.push_back(s.id); });
    EXPECT_EQ(seen, (std::vector<int>{1, 3, 5, 7, 9}));
}

TEST_P(StorageContract, ParcoursNonOrdonneVisiteToutUneFois) {
    for (int id = 1; id <= 100; ++id) st->add(sensor(id));
    long long sum = 0;
    int count     = 0;
    st->forEach([&](const Sensor& s) { sum += s.id; ++count; });
    EXPECT_EQ(count, 100);
    EXPECT_EQ(sum, 5050);
}

// ------------------------------------------------------------------ clear ----

TEST_P(StorageContract, ClearVideToutEtResteUtilisable) {
    for (int id = 1; id <= 50; ++id) st->add(sensor(id));
    st->clear();
    EXPECT_EQ(st->size(), 0u);
    EXPECT_EQ(st->get(1), nullptr);
    EXPECT_TRUE(st->validate());
    st->add(sensor(1));   // le stockage reste réutilisable après clear()
    EXPECT_EQ(st->size(), 1u);
}

// ------------------------------------------------- Stabilité des adresses ----

TEST_P(StorageContract, AdresseStableApresInsertionsMassives) {
    // Les 3 stratégies stockent un élément par nœud : un rehash (Hash, Hybrid)
    // ou un rééquilibrage (Tree) ne DÉPLACE PAS les éléments déjà présents.
    // C'est cette propriété qui rend l'index observateur de HybridStorage sûr.
    st->add(sensor(1));
    const Sensor* before = st->get(1);
    for (int id = 2; id <= 5000; ++id) st->add(sensor(id));    // plusieurs rehash
    EXPECT_EQ(st->get(1), before);
    EXPECT_TRUE(st->validate());
}

TEST_P(StorageContract, NomDeLaStrategie) {
    EXPECT_EQ(st->name(), toString(GetParam()));
}

INSTANTIATE_TEST_SUITE_P(Strategies, StorageContract, ALL_STORAGE_KINDS, testutil::kindName);
