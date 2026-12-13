// =============================================================================
//  main.cpp — Application console (démonstration F01–F11)
// =============================================================================
//
//  Toute la logique passe par la Facade StorageEngine : la console ne connaît
//  ni les conteneurs, ni les stratégies concrètes.
//
//  Robustesse de la saisie : chaque ligne est lue entière (std::getline) puis
//  convertie avec std::from_chars. Une saisie invalide redemande la valeur,
//  sans jamais laisser std::cin en état d'échec. La fin de l'entrée standard
//  (Ctrl+Z puis Entrée sous Windows) quitte proprement.
// =============================================================================
#include "storage/Errors.hpp"
#include "storage/SampleData.hpp"
#include "storage/StorageEngine.hpp"
#include "storage/Validator.hpp"

#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <optional>
#include <random>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX   // sinon <windows.h> définit les macros min/max (casse std::min)
#endif
#include <windows.h>
#endif

#include <algorithm>

using namespace storage;

namespace {

// ============================================================ Saisie robuste ==

/// Signal interne : l'entrée standard est fermée, donc on quitte.
struct EndOfInput {};

std::string readLine(const std::string& prompt) {
    std::cout << prompt << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) throw EndOfInput{};
    // Retire les espaces de début et de fin.
    const auto b = line.find_first_not_of(" \t\r");
    if (b == std::string::npos) return {};
    const auto e = line.find_last_not_of(" \t\r");
    return line.substr(b, e - b + 1);
}

/// Conversion texte vers nombre sans exception ni locale (std::from_chars).
template <class T>
std::optional<T> parseNumber(const std::string& text) {
    T v{};
    const char* first = text.data();
    const char* last  = text.data() + text.size();
    auto [ptr, ec]    = std::from_chars(first, last, v);
    if (ec != std::errc{} || ptr != last) return std::nullopt;   // tout doit être consommé
    return v;
}

template <class T>
T askNumber(const std::string& prompt) {
    for (;;) {
        if (auto v = parseNumber<T>(readLine(prompt))) return *v;
        std::cout << "  ! nombre invalide, recommencez.\n";
    }
}

/// Version « optionnelle » : une ligne vide signifie « inchangé » (pour F03).
template <class T>
std::optional<T> askOptionalNumber(const std::string& prompt) {
    for (;;) {
        const std::string line = readLine(prompt);
        if (line.empty()) return std::nullopt;
        if (auto v = parseNumber<T>(line)) return v;
        std::cout << "  ! nombre invalide (laisser vide pour ne pas modifier).\n";
    }
}

std::optional<std::string> askOptionalText(const std::string& prompt) {
    std::string line = readLine(prompt);
    if (line.empty()) return std::nullopt;
    return line;
}

bool askYesNo(const std::string& prompt) {
    for (;;) {
        const std::string l = readLine(prompt + " (o/n) : ");
        if (l == "o" || l == "O") return true;
        if (l == "n" || l == "N") return false;
    }
}

std::optional<bool> askOptionalBool(const std::string& prompt) {
    for (;;) {
        const std::string l = readLine(prompt + " (o/n, vide = inchange) : ");
        if (l.empty()) return std::nullopt;
        if (l == "o" || l == "O") return true;
        if (l == "n" || l == "N") return false;
    }
}

std::int64_t nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// ================================================================ Affichage ==

void printList(const std::vector<Sensor>& v, std::size_t maxRows = 30) {
    if (v.empty()) { std::cout << "  (aucun resultat)\n"; return; }
    const std::size_t shown = std::min(v.size(), maxRows);
    for (std::size_t i = 0; i < shown; ++i) std::cout << "  " << v[i] << '\n';
    if (v.size() > shown)
        std::cout << "  ... " << (v.size() - shown) << " autres (" << v.size() << " au total)\n";
}

// ============================================================== Application ==

class ConsoleApp {
public:
    int run() {
        std::cout << "=== Moteur de stockage de capteurs (C++20) ===\n";
        for (;;) {
            try {
                menu();
                const int choice = askNumber<int>("Choix : ");
                if (choice == 0) return 0;
                dispatch(choice);
            } catch (const EndOfInput&) {
                std::cout << "\nFin de l'entree : au revoir.\n";
                return 0;
            } catch (const StorageError& e) {
                // Erreurs métier : on informe l'utilisateur, le moteur est
                // resté cohérent (garantie forte).
                std::cout << "  ! " << e.what() << '\n';
            } catch (const std::exception& e) {
                std::cout << "  ! erreur inattendue : " << e.what() << '\n';
            }
        }
    }

private:
    void menu() const {
        std::cout << "\n[strategie : " << engine_.strategyName() << " | " << engine_.size()
                  << " capteur(s)]\n"
                  << "  1 Ajouter            2 Rechercher         3 Modifier\n"
                  << "  4 Supprimer          5 Afficher tout      6 Afficher (ordre id)\n"
                  << "  7 Intervalle d'ids   8 Filtrer            9 Statistiques\n"
                  << " 10 Reinitialiser     11 Changer strategie 12 Generer N capteurs\n"
                  << " 13 Verifier les index (validate)  14 Metriques (Decorator)\n"
                  << "  0 Quitter\n";
    }

    void dispatch(int c) {
        switch (c) {
            case 1:  cmdAdd(); break;
            case 2:  cmdFind(); break;
            case 3:  cmdUpdate(); break;
            case 4:  cmdRemove(); break;
            case 5:  printList(engine_.all()); break;
            case 6:  printList(engine_.allOrdered()); break;
            case 7:  cmdRange(); break;
            case 8:  cmdFilter(); break;
            case 9:  cmdStats(); break;
            case 10: engine_.reset(); std::cout << "  moteur vide, ressources liberees.\n"; break;
            case 11: cmdSwitch(); break;
            case 12: cmdGenerate(); break;
            case 13: std::cout << (engine_.validate() ? "  index coherents.\n" : "  ! INCOHERENCE\n"); break;
            case 14: cmdMetrics(); break;
            default: std::cout << "  ! choix inconnu\n";
        }
    }

    // F01
    void cmdAdd() {
        Sensor s;
        s.id        = askNumber<int>("  id (> 0)                 : ");
        s.name      = readLine("  nom                      : ");
        s.location  = readLine("  localisation             : ");
        s.type      = readLine("  type (speed|flow|occupancy|mixed) : ");
        s.speed     = askNumber<double>("  vitesse  [0-300]         : ");
        s.flow      = askNumber<double>("  debit    [0-10000]       : ");
        s.occupancy = askNumber<double>("  occupation [0-100]       : ");
        s.value     = askNumber<double>("  valeur principale        : ");
        s.timestamp = nowMs();
        s.active    = askYesNo("  actif ?");
        engine_.add(s);   // valide puis insère ; lève si invalide ou doublon
        std::cout << "  ajoute.\n";
    }

    // F02
    void cmdFind() {
        const int id = askNumber<int>("  id : ");
        if (auto s = engine_.find(id)) std::cout << "  " << *s << '\n';
        else                           std::cout << "  capteur " << id << " introuvable.\n";
    }

    // F03
    void cmdUpdate() {
        const int id = askNumber<int>("  id a modifier : ");
        if (!engine_.contains(id)) throw KeyNotFoundError(id);
        std::cout << "  (laisser vide pour conserver la valeur actuelle)\n";
        SensorPatch p;
        p.name      = askOptionalText("  nom          : ");
        p.location  = askOptionalText("  localisation : ");
        p.type      = askOptionalText("  type         : ");
        p.speed     = askOptionalNumber<double>("  vitesse      : ");
        p.flow      = askOptionalNumber<double>("  debit        : ");
        p.occupancy = askOptionalNumber<double>("  occupation   : ");
        p.value     = askOptionalNumber<double>("  valeur       : ");
        p.active    = askOptionalBool("  actif");
        p.timestamp = nowMs();   // une mise à jour rafraîchit l'horodatage
        engine_.update(id, p);
        std::cout << "  modifie : " << *engine_.find(id) << '\n';
    }

    // F04
    void cmdRemove() {
        const int id = askNumber<int>("  id a supprimer : ");
        std::cout << (engine_.remove(id) ? "  supprime.\n" : "  introuvable.\n");
    }

    // F07
    void cmdRange() {
        const int lo = askNumber<int>("  borne basse : ");
        const int hi = askNumber<int>("  borne haute : ");
        printList(engine_.range(lo, hi));
    }

    // F08
    void cmdFilter() {
        SensorFilter f;
        f.type     = askOptionalText("  type (vide = tous)         : ");
        f.location = askOptionalText("  localisation (vide = toutes) : ");
        f.active   = askOptionalBool("  actif");
        printList(engine_.filter(f));
    }

    // F09
    void cmdStats() const {
        const SensorStats s = engine_.stats();
        std::cout << std::fixed << std::setprecision(2)
                  << "  total     : " << s.total << '\n'
                  << "  actifs    : " << s.active << "   inactifs : " << s.inactive << '\n'
                  << "  moyennes  : valeur=" << s.meanValue << "  vitesse=" << s.meanSpeed
                  << "  debit=" << s.meanFlow << "  occupation=" << s.meanOccupancy << '\n';
        std::cout.unsetf(std::ios::fixed);
    }

    // F11
    void cmdSwitch() {
        const std::string t = readLine("  nouvelle strategie (tree|hash|hybrid) : ");
        const auto kind     = StorageFactory::parse(t);
        if (!kind) { std::cout << "  ! strategie inconnue\n"; return; }
        const std::size_t before = engine_.size();
        const auto t0 = std::chrono::steady_clock::now();
        engine_.switchStrategy(*kind);
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - t0).count();
        std::cout << "  migre vers '" << engine_.strategyName() << "' : " << before << " -> "
                  << engine_.size() << " capteurs en " << us << " us.\n";
    }

    // Données de démonstration
    void cmdGenerate() {
        const int n     = askNumber<int>("  combien de capteurs ? ");
        const int first = askNumber<int>("  premier id ? ");
        if (n <= 0 || first <= 0) { std::cout << "  ! valeurs > 0 attendues\n"; return; }
        std::mt19937_64 rng(42);   // graine fixe : démo reproductible
        int added = 0, skipped = 0;
        for (int i = 0; i < n; ++i) {
            const Sensor s = makeSampleSensor(first + i, rng);
            if (engine_.contains(s.id)) { ++skipped; continue; }
            engine_.add(s);
            ++added;
        }
        std::cout << "  " << added << " ajoutes, " << skipped << " deja presents.\n";
    }

    // Métriques par opération, mesurées par le Decorator InstrumentedStorage.
    void cmdMetrics() const {
        const InstrumentedStorage* inst = engine_.instrumentation();
        if (!inst) { std::cout << "  moteur non instrumente.\n"; return; }
        const StorageMetrics& m = inst->metrics();
        auto row = [](const char* name, const OpMetrics& op) {
            if (op.calls == 0) return;
            std::cout << "  " << std::left << std::setw(15) << name << std::right
                      << " appels=" << std::setw(8) << op.calls
                      << " erreurs=" << std::setw(4) << op.errors << std::fixed
                      << std::setprecision(1) << " moy=" << std::setw(9) << op.meanNs()
                      << " ns  max=" << op.maxNs << " ns\n";
            std::cout.unsetf(std::ios::fixed);
        };
        std::cout << "  (depuis la creation de la strategie courante)\n";
        row("put", m.put);         row("add", m.add);       row("update", m.update);
        row("erase", m.erase);     row("get", m.get);       row("range", m.range);
        row("forEach", m.forEach); row("forEachOrdered", m.forEachOrdered); row("clear", m.clear);
        std::cout << "  get : " << m.getHits << " trouves / " << m.getMisses << " absents\n";
    }

    // Moteur instrumenté : le Decorator est ajouté par la Factory, sans que le
    // reste de la console ait besoin de le savoir.
    StorageEngine engine_{StorageKind::Tree, StorageOptions{.instrumented = true}};
};

} // namespace

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);   // affichage correct des noms saisis avec accents
    SetConsoleCP(CP_UTF8);
#endif
    ConsoleApp app;
    return app.run();
}
