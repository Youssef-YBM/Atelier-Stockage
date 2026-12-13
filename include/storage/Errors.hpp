// =============================================================================
//  Errors.hpp — Hiérarchie d'exceptions du moteur de stockage   (M06, M07, T08)
// =============================================================================
//
//  std::runtime_error
//      └── StorageError              (racine : catch(const StorageError&) attrape tout)
//            ├── KeyNotFoundError    clé absente (update sur un id inexistant…)
//            ├── DuplicateKeyError   add() d'un id déjà présent
//            ├── InvalidSensorError  donnée hors des règles du Validator
//            └── InvariantViolation  index incohérents (ne doit jamais arriver)
//
//  Choix de conception :
//   * Une racine UNIQUE (StorageError) dérivée de std::runtime_error. On n'utilise
//     PAS l'héritage multiple (ex. InvalidSensorError : StorageError,
//     std::invalid_argument), car deux sous-objets std::exception rendraient
//     `catch (const std::exception&)` ambigu, et l'exception ne serait alors
//     attrapée par AUCUN des deux handlers.
//   * Les erreurs portant sur une clé mémorisent cette clé (key()) : le client
//     peut réagir sans analyser le message texte.
//   * Les constructeurs peuvent lever std::bad_alloc (construction du message) ;
//     c'est accepté : on est déjà sur un chemin d'erreur.
// =============================================================================
#pragma once

#include <stdexcept>
#include <string>

namespace storage {

/// Racine de toutes les erreurs « métier » du moteur.
class StorageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Opération demandant une clé qui n'existe pas (ex. update(42) sans capteur 42).
class KeyNotFoundError : public StorageError {
public:
    explicit KeyNotFoundError(int key)
        : StorageError("cle introuvable : " + std::to_string(key)), key_(key) {}
    [[nodiscard]] int key() const noexcept { return key_; }

private:
    int key_;
};

/// Insertion stricte (add) d'une clé déjà présente.
class DuplicateKeyError : public StorageError {
public:
    explicit DuplicateKeyError(int key)
        : StorageError("cle deja existante : " + std::to_string(key)), key_(key) {}
    [[nodiscard]] int key() const noexcept { return key_; }

private:
    int key_;
};

/// Capteur refusé par le Validator (champ vide, NaN, hors plage…).
/// Levée AVANT toute modification des index : l'état du moteur est inchangé.
class InvalidSensorError : public StorageError {
public:
    using StorageError::StorageError;
};

/// Violation d'un invariant interne (ex. index de HybridStorage désynchronisés).
/// Signale un BUG du moteur, pas une erreur de l'utilisateur.
class InvariantViolation : public StorageError {
public:
    using StorageError::StorageError;
};

} // namespace storage
