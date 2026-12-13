// =============================================================================
//  StorageFactory.hpp — Pattern FACTORY : point unique de construction
// =============================================================================
//
//  Pourquoi une Factory ?
//   * Le client (Facade, console, bench) ne connaît que IStorage et StorageKind :
//     il n'inclut jamais TreeStorage.hpp, HashStorage.hpp, etc.
//   * La PROPRIÉTÉ est explicite : on renvoie std::unique_ptr<IStorage>, donc
//     l'appelant devient l'unique propriétaire (M02). Aucun new/delete visible.
//   * Les réglages transverses sont centralisés ici : ressource mémoire pmr,
//     reserve() initial et, en phase 3, l'ajout du Decorator d'instrumentation.
//
//  Compromis : chaque nouvelle stratégie demande de modifier le switch de
//  create(). C'est acceptable pour 3 stratégies ; au-delà, on passerait à un
//  registre (map<StorageKind, fonction de création>).
// =============================================================================
#pragma once

#include "storage/IStorage.hpp"

#include <memory>
#include <memory_resource>
#include <optional>
#include <string_view>

namespace storage {

struct StorageOptions {
    /// Ressource mémoire des conteneurs. nullptr = std::pmr::get_default_resource().
    /// ⚠ Durée de vie : la ressource doit survivre au stockage créé (cas d'audit C5).
    std::pmr::memory_resource* resource = nullptr;

    /// Taille attendue : reserve() pour Hash et Hybrid (ignorée par Tree).
    std::size_t expectedSize = 0;

    /// true : la stratégie est enveloppée dans InstrumentedStorage (Decorator).
    bool instrumented = false;
};

class StorageFactory {
public:
    /// Crée la stratégie demandée. Ne renvoie jamais nullptr (lève bad_alloc
    /// ou std::invalid_argument si `kind` est hors de l'énumération).
    [[nodiscard]] static std::unique_ptr<IStorage> create(StorageKind kind,
                                                          const StorageOptions& opt = {});

    /// "tree" | "hash" | "hybrid" (insensible à la casse) vers StorageKind.
    [[nodiscard]] static std::optional<StorageKind> parse(std::string_view text) noexcept;
};

} // namespace storage
