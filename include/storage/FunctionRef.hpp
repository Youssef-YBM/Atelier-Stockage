// =============================================================================
//  FunctionRef.hpp — Référence NON PROPRIÉTAIRE vers un appelable
// =============================================================================
//
//  Pourquoi ne pas utiliser std::function pour les parcours (forEach…) ?
//   * std::function POSSÈDE une copie de l'appelable. Si la lambda capture
//     plus que quelques octets, il y a une allocation sur le tas. Dans un
//     benchmark de parcours, ce coût parasite fausserait les mesures.
//   * FunctionRef ne stocke que 2 pointeurs : l'adresse de l'appelable et une
//     fonction « trampoline ». Aucune allocation, et l'appel coûte une
//     indirection (comme un appel virtuel).
//
//  (C++26 ajoute std::function_ref ; en C++20 on l'écrit nous-mêmes.)
//
//  ⚠ DURÉE DE VIE (M05) : FunctionRef ne prolonge PAS la vie de l'appelable.
//    Usage correct  : en PARAMÈTRE de fonction, l'appelable vit pendant l'appel.
//        storage.forEach([&](const Sensor& s){ ... });          // OK
//    Usage INCORRECT : la stocker au-delà de l'expression qui l'a créée.
//        FunctionRef<void()> f = []{};  // la lambda temporaire meurt à la fin
//        f();                           // de la ligne → référence pendante (UB)
// =============================================================================
#pragma once

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace storage {

template <class Signature>
class FunctionRef; // seule la spécialisation R(Args...) est définie

template <class R, class... Args>
class FunctionRef<R(Args...)> {
public:
    /// Construit depuis n'importe quel appelable compatible (lambda, foncteur,
    /// pointeur de fonction). La contrainte exclut FunctionRef lui-même pour
    /// ne pas masquer le constructeur de copie.
    template <class F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, FunctionRef> &&
                 std::is_invocable_r_v<R, F&, Args...>)
    FunctionRef(F&& f) noexcept // NOLINT : conversion implicite voulue
        : obj_(const_cast<void*>(static_cast<const void*>(std::addressof(f)))),
          call_(&trampoline<std::remove_reference_t<F>>) {}

    FunctionRef(const FunctionRef&) noexcept            = default;
    FunctionRef& operator=(const FunctionRef&) noexcept = default;

    R operator()(Args... args) const {
        return call_(obj_, std::forward<Args>(args)...);
    }

private:
    /// Reconvertit le void* vers le vrai type de l'appelable, puis l'invoque.
    template <class F>
    static R trampoline(void* obj, Args... args) {
        return std::invoke(*static_cast<F*>(obj), std::forward<Args>(args)...);
    }

    void* obj_;                     ///< adresse de l'appelable (non possédé)
    R (*call_)(void*, Args...);     ///< trampoline typé
};

} // namespace storage
