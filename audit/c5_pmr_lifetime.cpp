// =============================================================================
//  C5 — Ressource std::pmr détruite avant le conteneur
// =============================================================================
//  Un conteneur pmr ne POSSÈDE PAS sa memory_resource : il garde seulement
//  un pointeur vers elle. La ressource doit donc vivre PLUS LONGTEMPS que
//  le conteneur.
//
//  BUG  : la ressource est une variable locale de la fonction qui renvoie le
//         conteneur. À la sortie de la fonction, la ressource est détruite et
//         libère ses blocs, mais le conteneur renvoyé pointe encore dedans.
//  Outil: AddressSanitizer → "heap-use-after-free" (lecture de v[0]).
//  FIX  : regrouper ressource et conteneur dans un objet, avec la ressource
//         déclarée AVANT le conteneur. Les membres sont construits dans l'ordre
//         de déclaration et détruits dans l'ordre INVERSE, donc le conteneur
//         meurt avant sa ressource. C'est la règle appliquée dans les tests
//         (test_pmr.cpp) et dans les benchmarks.
//         L'objet est rendu NON copiable et NON déplaçable : une copie
//         pointerait vers la ressource de l'original.
// =============================================================================
#include <iostream>
#include <memory>
#include <memory_resource>
#include <vector>

#ifdef AUDIT_BUG
namespace {
std::pmr::vector<int> makeValues() {
    std::pmr::monotonic_buffer_resource pool;    // locale : détruite au return
    std::pmr::vector<int> v(&pool);
    for (int i = 0; i < 1000; ++i) v.push_back(i);
    return v;                                    // v pointe vers des blocs de `pool`
}
} // namespace

int main() {
    std::cout << "[C5 BUG] conteneur qui survit a sa ressource pmr\n";
    std::pmr::vector<int> v = makeValues();      // la ressource n'existe plus
    std::cout << "v[0] = " << v[0] << '\n';      // UB : lecture de mémoire libérée
    return 0;
}
#else
namespace {
/// Ressource et conteneur liés : l'ORDRE DES MEMBRES garantit la bonne durée de vie.
class PooledValues {
public:
    PooledValues() = default;
    PooledValues(const PooledValues&)            = delete;
    PooledValues& operator=(const PooledValues&) = delete;
    PooledValues(PooledValues&&)                 = delete;
    PooledValues& operator=(PooledValues&&)      = delete;

    std::pmr::vector<int>& values() noexcept { return values_; }

private:
    std::pmr::monotonic_buffer_resource pool_;          // 1. construite en premier
    std::pmr::vector<int>               values_{&pool_}; // 2. détruit en premier
};

/// Pour « renvoyer » un tel objet, on transfère la propriété via unique_ptr :
/// l'adresse de pool_ ne change jamais.
std::unique_ptr<PooledValues> makeValues() {
    auto pv = std::make_unique<PooledValues>();
    for (int i = 0; i < 1000; ++i) pv->values().push_back(i);
    return pv;
}
} // namespace

int main() {
    std::cout << "[C5 FIX] ressource declaree avant le conteneur, objet non deplacable\n";
    auto pv = makeValues();
    const auto& v = pv->values();
    std::cout << "v[0] = " << v[0] << ", v[999] = " << v[999] << ", taille = " << v.size() << '\n';
    const bool ok = v.size() == 1000 && v[0] == 0 && v[999] == 999;
    std::cout << (ok ? "OK\n" : "ECHEC\n");
    return ok ? 0 : 1;
}
#endif
