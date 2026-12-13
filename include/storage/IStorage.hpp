// =============================================================================
//  IStorage.hpp — Interface commune des stratégies de stockage (pattern STRATEGY)
// =============================================================================
//
//  Implémentations prévues (phase 2) :
//    TreeStorage   : std::pmr::map<int, Sensor>             (ordonné, O(log n))
//    HashStorage   : std::pmr::unordered_map<int, Sensor>   (haché, O(1) moyen)
//    HybridStorage : unordered_map propriétaire + map<int, Sensor*> observateur
//    InstrumentedStorage : DECORATOR qui enveloppe n'importe quel IStorage
//
//  CONTRAT FONCTIONNEL (identique pour toutes les stratégies, vérifié par
//  les tests paramétrés) :
//
//  | Méthode        | Comportement                                     | Garantie d'exception |
//  |----------------|--------------------------------------------------|----------------------|
//  | put(s)         | insère, ou remplace si l'id existe ;             | forte                |
//  |                | renvoie true si c'est une insertion              |                      |
//  | add(s)         | insère ; DuplicateKeyError si l'id existe        | forte                |
//  | update(s)      | remplace ; KeyNotFoundError si l'id est absent   | forte                |
//  | get(id)        | pointeur OBSERVATEUR, ou nullptr si absent       | nothrow (sauf bug)   |
//  | erase(id)      | true si une clé a été supprimée                  | nothrow en pratique  |
//  | range(lo, hi)  | ids dans [lo, hi] INCLUS, triés croissants ;     | forte (lecture)      |
//  |                | vide si lo > hi                                  |                      |
//  | forEachOrdered | visite par id croissant                          | dépend du visiteur   |
//  | forEach        | visite dans un ordre NON spécifié (le plus       | dépend du visiteur   |
//  |                | rapide pour la stratégie)                        |                      |
//  | size / clear   | taille ; vidage et libération des nœuds          | noexcept             |
//  | validate()     | true si les structures internes sont cohérentes  | nothrow (sauf bug)   |
//
//  RESPONSABILITÉS :
//   * La VALIDATION des données est faite par la Facade (StorageEngine), pas ici.
//     Une stratégie ne fait que du stockage (responsabilité unique). Cela permet
//     aussi de mesurer le coût pur des conteneurs dans les benchmarks.
//   * Les stratégies sont NON COPIABLES (on manipule toujours un
//     unique_ptr<IStorage>). Copier une HybridStorage copierait des pointeurs
//     vers les objets de l'ORIGINAL, d'où des références pendantes.
//
//  ⚠ get() renvoie un pointeur NON PROPRIÉTAIRE (M05, cas d'audit C3) :
//    il devient pendant après erase(id), clear() ou la destruction du moteur.
//    Il ne doit pas être conservé au-delà de la prochaine modification.
//    (La Facade proposera find() -> std::optional<Sensor>, une copie sûre.)
// =============================================================================
#pragma once

#include "storage/FunctionRef.hpp"
#include "storage/Sensor.hpp"

#include <cstddef>
#include <string_view>
#include <vector>

namespace storage {

/// Stratégies disponibles (utilisé par la Factory et pour F11).
enum class StorageKind { Tree, Hash, Hybrid };

/// Nom lisible d'une stratégie ("tree", "hash", "hybrid").
[[nodiscard]] std::string_view toString(StorageKind k) noexcept;

/// Visiteur en lecture seule utilisé par les parcours.
using SensorVisitor = FunctionRef<void(const Sensor&)>;

class IStorage {
public:
    virtual ~IStorage() = default;   // destruction polymorphe via unique_ptr<IStorage>

    // ---- Écriture -----------------------------------------------------------
    virtual bool put(const Sensor& s)    = 0;  // F01 (sujet avancé) : insérer ou remplacer
    virtual void add(const Sensor& s)    = 0;  // F01 (sujet simplifié) : insertion stricte
    virtual void update(const Sensor& s) = 0;  // F03 : remplacement d'un existant
    virtual bool erase(int id)           = 0;  // F04

    // ---- Lecture ------------------------------------------------------------
    [[nodiscard]] virtual const Sensor* get(int id) const = 0;         // F02
    [[nodiscard]] virtual std::vector<int> range(int lo, int hi) const = 0; // F07
    virtual void forEachOrdered(SensorVisitor visit) const = 0;       // F06
    virtual void forEach(SensorVisitor visit) const        = 0;       // F05, F08, F09

    // ---- Gestion ------------------------------------------------------------
    [[nodiscard]] virtual std::size_t size() const noexcept = 0;
    virtual void clear() noexcept = 0;                                // F10
    [[nodiscard]] virtual bool validate() const = 0;                  // cohérence des index
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    [[nodiscard]] bool empty() const noexcept { return size() == 0; }

protected:
    // Construction réservée aux classes dérivées. Copie et déplacement INTERDITS
    // au niveau de l'interface (évite le slicing et les copies accidentelles).
    IStorage() = default;
    IStorage(const IStorage&)            = delete;
    IStorage& operator=(const IStorage&) = delete;
    IStorage(IStorage&&)                 = delete;
    IStorage& operator=(IStorage&&)      = delete;
};

} // namespace storage
