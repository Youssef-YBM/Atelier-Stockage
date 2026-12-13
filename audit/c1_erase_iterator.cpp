// =============================================================================
//  C1 — Itérateur utilisé après erase
// =============================================================================
//  BUG  : dans une boucle, m.erase(it) détruit le nœud pointé par `it`, puis
//         ++it lit les liens de ce nœud libéré (heap-use-after-free).
//  FIX  : utiliser la valeur de retour de erase() (l'itérateur suivant, qui
//         reste valide), ou std::erase_if (C++20), qui fait cela pour nous.
//  Outil: AddressSanitizer → "heap-use-after-free".
//  Règle (std::map) : erase n'invalide QUE les itérateurs vers l'élément effacé.
//
//  Limite d'ASan, observée en pratique : le `++it` seul n'est PAS signalé.
//  Pour std::map, ++it appelle _Rb_tree_increment, qui est compilée dans
//  libstdc++.so, SANS instrumentation ASan. Sa lecture du nœud libéré passe
//  donc inaperçue, et le programme « semble marcher ». ASan ne voit que les
//  accès faits dans du code compilé avec -fsanitize=address. Le bug ci-dessous
//  lit donc aussi it->first après erase (cas typique : un log), dans notre code.
// =============================================================================
#include <iostream>
#include <map>

namespace {

std::map<int, int> makeMap() {
    std::map<int, int> m;
    for (int i = 1; i <= 10; ++i) m[i] = i * 10;
    return m;
}

bool isEven(int k) { return k % 2 == 0; }

} // namespace

#ifdef AUDIT_BUG
int main() {
    std::cout << "[C1 BUG] erase(it) puis ++it sur un iterateur invalide\n";
    auto m = makeMap();
    for (auto it = m.begin(); it != m.end(); ++it) {   // ++it après erase : UB
        if (isEven(it->first)) {
            m.erase(it);                                // `it` devient invalide ici
            std::cout << "supprime " << it->first << '\n';   // lecture du nœud libéré
        }
    }
    std::cout << "taille = " << m.size() << " (resultat non fiable)\n";
    return 0;
}
#else
int main() {
    std::cout << "[C1 FIX] it = m.erase(it)  puis  std::erase_if\n";

    // Correction 1 : erase renvoie l'itérateur suivant, toujours valide.
    auto m1 = makeMap();
    for (auto it = m1.begin(); it != m1.end(); /* pas de ++ ici */) {
        if (isEven(it->first)) {
            const int key = it->first;   // on lit AVANT erase
            it = m1.erase(it);
            std::cout << "supprime " << key << '\n';
        } else {
            ++it;
        }
    }

    // Correction 2 (C++20) : l'algorithme gère lui-même les itérateurs.
    auto m2 = makeMap();
    const auto removed = std::erase_if(m2, [](const auto& kv) { return isEven(kv.first); });

    std::cout << "taille m1 = " << m1.size() << ", taille m2 = " << m2.size()
              << " (" << removed << " supprimes)\n";
    const bool ok = m1.size() == 5 && m2.size() == 5 && m1 == m2;
    std::cout << (ok ? "OK\n" : "ECHEC\n");
    return ok ? 0 : 1;
}
#endif
