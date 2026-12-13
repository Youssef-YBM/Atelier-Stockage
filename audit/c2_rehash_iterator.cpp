// =============================================================================
//  C2 — Itérateur de unordered_map invalidé par un rehash
// =============================================================================
//  BUG  : on garde un itérateur, puis des insertions font dépasser le facteur
//         de charge. Le rehash réorganise le tableau de buckets, ce qui
//         invalide TOUS les itérateurs. Les utiliser ensuite (*it, ++it) est
//         un comportement indéfini : en pratique, des éléments sautés ou
//         répétés pendant un parcours.
//  Outil: le mode debug de libstdc++ (-D_GLIBCXX_DEBUG) : "attempt to
//         dereference a singular iterator". ASan NE le voit PAS, car le nœud
//         n'est pas libéré : c'est un bug logique, pas un accès mémoire invalide.
//  FIX  : (1) garder un POINTEUR ou une RÉFÉRENCE vers l'élément : un rehash
//             ne déplace pas les nœuds, donc ils restent valides ;
//         (2) ou garder la CLÉ, et refaire find() après les insertions ;
//         (3) ou reserve() en amont : aucun rehash tant que
//             size() <= bucket_count() * max_load_factor().
//  C'est exactement la propriété utilisée par HybridStorage (order_ stocke des
//  Sensor* vers les nœuds de data_).
// =============================================================================
#include <iostream>
#include <unordered_map>

#ifdef AUDIT_BUG
int main() {
    std::cout << "[C2 BUG] iterateur conserve a travers un rehash\n";
    std::unordered_map<int, int> m;
    for (int i = 0; i < 8; ++i) m.emplace(i, i);

    auto it = m.find(3);
    const auto bucketsBefore = m.bucket_count();
    for (int i = 100; i < 1000; ++i) m.emplace(i, i);   // provoque plusieurs rehash
    std::cout << "buckets : " << bucketsBefore << " -> " << m.bucket_count() << '\n';

    std::cout << "valeur = " << it->second << '\n';      // UB : itérateur invalidé
    return 0;
}
#else
int main() {
    std::cout << "[C2 FIX] pointeur stable / cle / reserve()\n";
    std::unordered_map<int, int> m;
    for (int i = 0; i < 8; ++i) m.emplace(i, i);

    // (1) Pointeur vers l'élément : il survit au rehash.
    int* value = &m.find(3)->second;
    // (2) Clé : on refait la recherche plus tard.
    const int key = 3;

    const auto bucketsBefore = m.bucket_count();
    for (int i = 100; i < 1000; ++i) m.emplace(i, i);
    std::cout << "buckets : " << bucketsBefore << " -> " << m.bucket_count() << " (rehash)\n";

    const bool okPtr = (*value == 3) && (value == &m.find(key)->second);
    std::cout << "(1) pointeur toujours valide et identique : " << (okPtr ? "oui" : "NON") << '\n';

    // (3) reserve() : on vérifie qu'aucun rehash ne se produit.
    std::unordered_map<int, int> r;
    r.reserve(1000);
    const auto bucketsReserved = r.bucket_count();
    r.emplace(0, 0);
    auto it = r.find(0);
    for (int i = 1; i < 1000; ++i) r.emplace(i, i);
    const bool okReserve = (r.bucket_count() == bucketsReserved) && it->second == 0;
    std::cout << "(3) apres reserve(1000) : buckets " << bucketsReserved << " -> "
              << r.bucket_count() << ", iterateur valide : " << (okReserve ? "oui" : "NON") << '\n';

    const bool ok = okPtr && okReserve;
    std::cout << (ok ? "OK\n" : "ECHEC\n");
    return ok ? 0 : 1;
}
#endif
