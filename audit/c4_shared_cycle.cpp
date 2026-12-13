// =============================================================================
//  C4 — Cycle de propriété créé avec shared_ptr
// =============================================================================
//  Contexte : une Zone (ex. "A1-Nord") possède ses capteurs, et chaque capteur
//  connaît sa zone.
//  BUG  : Zone --shared_ptr--> Capteur et Capteur --shared_ptr--> Zone.
//         Quand le dernier pointeur externe disparaît, chaque objet garde
//         l'autre en vie : les compteurs ne tombent jamais à 0, d'où une FUITE.
//  Outil: LeakSanitizer (inclus dans ASan sous Linux) → "detected memory leaks",
//         et ici un compteur d'instances vivantes.
//  FIX  : le lien « remontant » (Capteur → Zone) devient un weak_ptr : il
//         observe sans posséder, et lock() renvoie nullptr si la zone est morte.
// =============================================================================
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

int g_alive = 0;   // compteur d'instances vivantes (Zone + Probe)

struct Zone;

struct Probe {
    explicit Probe(int i) : id(i) { ++g_alive; }
    ~Probe() { --g_alive; }
    int id;
#ifdef AUDIT_BUG
    std::shared_ptr<Zone> zone;   // BUG : possède sa zone
#else
    std::weak_ptr<Zone> zone;     // FIX : observe sa zone
#endif
};

struct Zone {
    explicit Zone(std::string n) : name(std::move(n)) { ++g_alive; }
    ~Zone() { --g_alive; }
    std::string name;
    std::vector<std::shared_ptr<Probe>> probes;   // la zone possède ses capteurs
};

void scenario() {
    auto zone = std::make_shared<Zone>("A1-Nord");
    for (int i = 1; i <= 3; ++i) {
        auto p  = std::make_shared<Probe>(i);
        p->zone = zone;
        zone->probes.push_back(p);
    }
    std::cout << "  zone.use_count()     = " << zone.use_count()
#ifdef AUDIT_BUG
              << "  (1 local + 3 capteurs)\n";
#else
              << "  (1 local seulement : weak_ptr ne compte pas)\n";
    // Utilisation correcte d'un weak_ptr : lock() donne un shared_ptr temporaire.
    if (auto z = zone->probes[0]->zone.lock())
        std::cout << "  capteur 1 -> zone '" << z->name << "'\n";
#endif
    std::cout << "  objets vivants (dans la portee) = " << g_alive << '\n';
}   // `zone` local détruit ici

} // namespace

int main() {
#ifdef AUDIT_BUG
    std::cout << "[C4 BUG] cycle shared_ptr Zone <-> Capteur\n";
#else
    std::cout << "[C4 FIX] lien remontant en weak_ptr\n";
#endif
    scenario();
    std::cout << "  objets vivants apres la portee  = " << g_alive
              << (g_alive == 0 ? "  -> tout est libere\n" : "  -> FUITE (cycle)\n");
#ifdef AUDIT_BUG
    return 0;   // LeakSanitizer signalera la fuite à la sortie
#else
    std::cout << (g_alive == 0 ? "OK\n" : "ECHEC\n");
    return g_alive == 0 ? 0 : 1;
#endif
}
