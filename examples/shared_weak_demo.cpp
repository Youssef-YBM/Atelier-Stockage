// =============================================================================
//  shared_weak_demo.cpp — M03 : shared_ptr et weak_ptr dans un exemple distinct
// =============================================================================
//
//  Le moteur utilise unique_ptr, car la propriété est EXCLUSIVE : le moteur
//  possède sa stratégie. Cet exemple montre le cas où la propriété est
//  PARTAGÉE, et comment l'observer sans la prolonger.
//
//  Scénario : un registre de capteurs « vivants » partagés entre plusieurs
//  consommateurs.
//    * Registry  : possède les capteurs   → shared_ptr<Sensor>
//    * Alarm     : garde un capteur en vie tant qu'elle est active → shared_ptr
//    * Dashboard : affiche un capteur s'il existe encore, sans le retenir → weak_ptr
//
//  Points illustrés :
//    1. use_count() évolue avec chaque copie de shared_ptr ;
//    2. weak_ptr ne compte pas dans use_count() ;
//    3. lock() renvoie un shared_ptr temporaire, ou nullptr si l'objet est mort ;
//    4. un objet est détruit quand le DERNIER shared_ptr disparaît, ce qui
//       n'est pas forcément quand le registre l'oublie ;
//    5. comparaison : un pointeur brut observateur serait pendant (cas C3) ;
//       un weak_ptr, lui, SAIT que l'objet est mort.
//  Coût : un bloc de contrôle (compteurs atomiques). make_shared alloue objet
//  et bloc de contrôle en une seule fois.
// =============================================================================
#include "storage/Sensor.hpp"

#include <iostream>
#include <map>
#include <memory>
#include <string>

using storage::Sensor;

namespace {

struct Registry {
    std::map<int, std::shared_ptr<Sensor>> sensors;
    void add(int id, std::string name) {
        auto s  = std::make_shared<Sensor>();   // une seule allocation (objet + compteurs)
        s->id   = id;
        s->name = std::move(name);
        sensors[id] = std::move(s);
    }
    std::shared_ptr<Sensor> get(int id) const {
        auto it = sensors.find(id);
        return it == sensors.end() ? nullptr : it->second;
    }
    void remove(int id) { sensors.erase(id); }
};

struct Dashboard {
    std::weak_ptr<Sensor> watched;   // observe sans posséder
    void show(const char* moment) const {
        if (auto s = watched.lock())  // shared_ptr temporaire : l'objet ne peut pas mourir pendant l'affichage
            std::cout << "  [dashboard " << moment << "] capteur " << s->id << " '" << s->name
                      << "' (use_count pendant lock = " << s.use_count() << ")\n";
        else
            std::cout << "  [dashboard " << moment << "] capteur disparu (weak_ptr expire)\n";
    }
};

struct Alarm {
    std::shared_ptr<Sensor> target;   // retient le capteur tant que l'alarme existe
};

} // namespace

int main() {
    std::cout << "=== M03 : shared_ptr / weak_ptr ===\n";
    Registry reg;
    reg.add(1, "S-001");
    reg.add(2, "S-002");

    Dashboard dash1{reg.get(1)};   // weak_ptr construit depuis un shared_ptr
    Dashboard dash2{reg.get(2)};
    std::cout << "1) apres creation : use_count(S-001) = " << reg.get(1).use_count() - 1
              << " (registre seul ; le weak_ptr ne compte pas)\n";

    Alarm alarm{reg.get(2)};
    std::cout << "2) une alarme retient S-002 : use_count = " << alarm.target.use_count() << '\n';

    dash1.show("avant suppression");
    dash2.show("avant suppression");

    std::cout << "3) le registre supprime S-001 et S-002\n";
    reg.remove(1);
    reg.remove(2);
    dash1.show("apres suppression");   // S-001 : plus aucun propriétaire, donc détruit
    dash2.show("apres suppression");   // S-002 : encore retenu par l'alarme
    std::cout << "   expired(S-001) = " << std::boolalpha << dash1.watched.expired()
              << ", expired(S-002) = " << dash2.watched.expired() << '\n';

    std::cout << "4) l'alarme est levee (reset)\n";
    alarm.target.reset();              // dernier propriétaire de S-002
    dash2.show("apres reset alarme");
    std::cout << "   expired(S-002) = " << dash2.watched.expired() << '\n';

    std::cout << "5) Avec un pointeur brut a la place du weak_ptr, l'etape 3 aurait\n"
                 "   lu un objet detruit (comportement indefini, voir audit C3).\n"
                 "   Pour un cycle de shared_ptr et sa correction par weak_ptr, voir audit C4.\n";
    return 0;
}
