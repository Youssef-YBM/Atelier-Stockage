// =============================================================================
//  C3 — Pointeur observateur utilisé après destruction de son objet
// =============================================================================
//  BUG  : IStorage::get() renvoie un `const Sensor*` NON propriétaire. Si on le
//         garde, puis qu'on efface le capteur, le pointeur désigne un nœud
//         libéré (heap-use-after-free).
//  Outil: AddressSanitizer.
//  FIX  : (1) ne jamais conserver un observateur au-delà d'une modification :
//             refaire get() après chaque mutation ;
//         (2) mieux : passer par la Facade, dont find() renvoie une COPIE
//             (std::optional<Sensor>) indépendante du stockage ;
//         (3) en cas de partage réel de la durée de vie : shared_ptr/weak_ptr
//             (voir examples/shared_weak_demo.cpp).
// =============================================================================
#include "storage/SampleData.hpp"
#include "storage/StorageEngine.hpp"
#include "storage/TreeStorage.hpp"

#include <iostream>
#include <random>

using namespace storage;

namespace {
Sensor sample(int id) {
    std::mt19937_64 rng(1);
    return makeSampleSensor(id, rng);
}
} // namespace

#ifdef AUDIT_BUG
int main() {
    std::cout << "[C3 BUG] pointeur garde apres erase()\n";
    TreeStorage st;
    st.add(sample(5));
    const Sensor* p = st.get(5);   // observateur vers le nœud de la map
    st.erase(5);                   // le nœud est détruit : p est pendant
    std::cout << "vitesse = " << p->speed << '\n';   // UB : lecture d'un nœud libéré
    return 0;
}
#else
int main() {
    std::cout << "[C3 FIX] copie via la Facade / pas d'observateur apres mutation\n";

    // (1) Discipline : relire après la mutation.
    TreeStorage st;
    st.add(sample(5));
    const double speedBefore = st.get(5)->speed;   // utilisé immédiatement
    st.erase(5);
    const bool gone = (st.get(5) == nullptr);      // nouvelle lecture

    // (2) Facade : find() renvoie une copie qui ne dépend plus du stockage.
    StorageEngine engine(StorageKind::Tree);
    engine.add(sample(5));
    std::optional<Sensor> copy = engine.find(5);
    engine.remove(5);
    const bool copyValid = copy.has_value() && copy->id == 5;

    std::cout << "vitesse lue avant erase = " << speedBefore << '\n'
              << "get(5) apres erase = nullptr : " << (gone ? "oui" : "NON") << '\n'
              << "copie toujours utilisable  : " << (copyValid ? "oui" : "NON")
              << " (vitesse " << copy->speed << ")\n";
    const bool ok = gone && copyValid;
    std::cout << (ok ? "OK\n" : "ECHEC\n");
    return ok ? 0 : 1;
}
#endif
