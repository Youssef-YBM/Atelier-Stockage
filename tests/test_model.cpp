// =============================================================================
//  test_model.cpp — Phase 1 : modèle, validation, exceptions, FunctionRef
// =============================================================================
#include "storage/Errors.hpp"
#include "storage/FunctionRef.hpp"
#include "storage/IStorage.hpp"
#include "storage/Sensor.hpp"
#include "storage/Validator.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <sstream>
#include <type_traits>

using namespace storage;

namespace {

/// Capteur valide de référence : chaque test en modifie UN champ.
Sensor validSensor() {
    return Sensor{.id = 1, .name = "S-001", .location = "A1-Nord", .type = "speed",
                  .speed = 87.5, .flow = 1200.0, .occupancy = 35.0, .value = 87.5,
                  .timestamp = 1'700'000'000'000, .active = true};
}

} // namespace

// ---------------------------------------------------------------- Validator --

TEST(Validator, AccepteUnCapteurValide) {
    EXPECT_TRUE(Validator::isValid(validSensor()));
    EXPECT_NO_THROW(Validator::check(validSensor()));
}

TEST(Validator, AccepteLesBornesInclusives) {
    Sensor s = validSensor();
    s.speed = 0.0;   s.flow = 0.0;      s.occupancy = 0.0;   s.timestamp = 0;
    EXPECT_TRUE(Validator::isValid(s));
    s.speed = 300.0; s.flow = 10000.0;  s.occupancy = 100.0;
    EXPECT_TRUE(Validator::isValid(s));
    s.name = std::string(64, 'x');      // exactement 64 caractères : accepté
    EXPECT_TRUE(Validator::isValid(s));
}

TEST(Validator, RefuseIdNulOuNegatif) {
    Sensor s = validSensor();
    s.id = 0;  EXPECT_FALSE(Validator::isValid(s));
    s.id = -5; EXPECT_FALSE(Validator::isValid(s));
}

TEST(Validator, RefuseTextesVidesOuTropLongs) {
    Sensor s = validSensor();
    s.name = "";                      EXPECT_FALSE(Validator::isValid(s));
    s = validSensor(); s.location = ""; EXPECT_FALSE(Validator::isValid(s));
    s = validSensor(); s.name = std::string(65, 'x'); EXPECT_FALSE(Validator::isValid(s));
}

TEST(Validator, RefuseTypeInconnu) {
    Sensor s = validSensor();
    s.type = "temperature";
    EXPECT_FALSE(Validator::isValid(s));
}

TEST(Validator, RefuseValeursHorsPlage) {
    Sensor s = validSensor(); s.occupancy = 150.0; EXPECT_FALSE(Validator::isValid(s));
    s = validSensor(); s.speed = -1.0;             EXPECT_FALSE(Validator::isValid(s));
    s = validSensor(); s.flow = 10000.01;          EXPECT_FALSE(Validator::isValid(s));
    s = validSensor(); s.timestamp = -1;           EXPECT_FALSE(Validator::isValid(s));
}

TEST(Validator, RefuseNaNEtInfini) {
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr double inf = std::numeric_limits<double>::infinity();
    Sensor s = validSensor(); s.speed = nan;     EXPECT_FALSE(Validator::isValid(s));
    s = validSensor(); s.occupancy = nan;        EXPECT_FALSE(Validator::isValid(s));
    s = validSensor(); s.value = inf;            EXPECT_FALSE(Validator::isValid(s));
    s = validSensor(); s.value = -inf;           EXPECT_FALSE(Validator::isValid(s));
}

TEST(Validator, CheckLeveInvalidSensorErrorAvecTousLesProblemes) {
    Sensor s = validSensor();
    s.id = -1;
    s.name = "";
    s.occupancy = 150.0;
    try {
        Validator::check(s);
        FAIL() << "InvalidSensorError attendue";
    } catch (const InvalidSensorError& e) {
        const std::string msg = e.what();
        EXPECT_NE(msg.find("id"), std::string::npos);
        EXPECT_NE(msg.find("name"), std::string::npos);
        EXPECT_NE(msg.find("occupancy"), std::string::npos);
    }
    EXPECT_EQ(Validator::problems(s).size(), 3u);
}

// --------------------------------------------------------------- Exceptions --

TEST(Errors, HierarchieAttrapableParLaRacine) {
    EXPECT_THROW(throw KeyNotFoundError(3), StorageError);
    EXPECT_THROW(throw DuplicateKeyError(3), StorageError);
    EXPECT_THROW(throw InvalidSensorError("x"), StorageError);
    EXPECT_THROW(throw InvariantViolation("x"), StorageError);
    // ... et par std::exception (une seule base : pas d'ambiguïté)
    EXPECT_THROW(throw InvalidSensorError("x"), std::exception);
}

TEST(Errors, LesErreursDeCleMemorisentLaCle) {
    try { throw KeyNotFoundError(42); } catch (const KeyNotFoundError& e) { EXPECT_EQ(e.key(), 42); }
    try { throw DuplicateKeyError(7); } catch (const DuplicateKeyError& e) { EXPECT_EQ(e.key(), 7); }
}

// ------------------------------------------------------------- Patch/Sensor --

TEST(Sensor, ApplyPatchNeModifiePasLOriginal) {
    const Sensor base = validSensor();
    SensorPatch p;
    p.speed  = 42.0;
    p.active = false;
    const Sensor out = applyPatch(base, p);
    EXPECT_EQ(out.speed, 42.0);
    EXPECT_FALSE(out.active);
    EXPECT_EQ(out.name, base.name);          // champ non patché : inchangé
    EXPECT_EQ(base.speed, 87.5);             // original intact
    EXPECT_TRUE(base.active);
}

TEST(Sensor, EgaliteChampParChamp) {
    Sensor a = validSensor(), b = validSensor();
    EXPECT_EQ(a, b);
    b.flow += 1.0;
    EXPECT_NE(a, b);
}

TEST(Sensor, AffichageContientLesChampsPrincipaux) {
    std::ostringstream os;
    os << validSensor();
    EXPECT_NE(os.str().find("S-001"), std::string::npos);
    EXPECT_NE(os.str().find("actif"), std::string::npos);
}

// -------------------------------------------------------------- FunctionRef --

TEST(FunctionRef, AppelleUneLambdaAvecCapture) {
    int total = 0;
    auto add  = [&total](int x) { total += x; };
    FunctionRef<void(int)> f(add);
    f(3);
    f(4);
    EXPECT_EQ(total, 7);
}

TEST(FunctionRef, NeFaitQueDeuxPointeurs) {
    // Aucune allocation : la taille est fixe, quelle que soit la capture.
    EXPECT_EQ(sizeof(FunctionRef<void(const Sensor&)>), 2 * sizeof(void*));
}

// ---------------------------------------------------------------- IStorage --

TEST(IStorage, InterfaceNonCopiableNonDeplacable) {
    static_assert(!std::is_copy_constructible_v<IStorage>);
    static_assert(!std::is_move_constructible_v<IStorage>);
    static_assert(std::has_virtual_destructor_v<IStorage>);
    EXPECT_EQ(toString(StorageKind::Hybrid), "hybrid");
}
