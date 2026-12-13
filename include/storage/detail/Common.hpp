// =============================================================================
//  detail/Common.hpp — Outils internes partagés par les stratégies
// =============================================================================
#pragma once

#include "storage/Sensor.hpp"

#include <cassert>
#include <type_traits>
#include <utility>

namespace storage::detail {

// Le déplacement d'un Sensor ne peut pas lever d'exception (std::string est
// noexcept-movable avec std::allocator). C'est la base de assignStrong().
static_assert(std::is_nothrow_move_assignable_v<Sensor>,
              "Sensor doit etre noexcept-move-assignable pour la garantie forte");

/// Remplace `dst` par `src` avec la GARANTIE FORTE (M07).
///
/// Un `dst = src` direct copie champ par champ. Si la copie d'une std::string
/// lève bad_alloc au milieu, `dst` reste à moitié modifié (garantie basique).
/// Ici on applique « copier puis échanger » :
///   1. copie dans un temporaire : peut lever, mais `dst` n'est pas touché ;
///   2. déplacement dans `dst`  : noexcept, ne peut plus échouer.
inline void assignStrong(Sensor& dst, const Sensor& src) {
    Sensor tmp(src);          // (1) peut lever, dst intact
    dst = std::move(tmp);     // (2) noexcept
}

} // namespace storage::detail

// -----------------------------------------------------------------------------
//  SS_CHECK_INVARIANTS : en mode « paranoïaque » (preset debug, option CMake
//  SS_PARANOID=ON), chaque mutation revérifie validate(). Cela coûte O(n) par
//  opération, donc c'est désactivé en Release (benchmarks).
// -----------------------------------------------------------------------------
#if defined(SS_PARANOID)
#define SS_CHECK_INVARIANTS() assert(this->validate() && "invariant de stockage viole")
#else
#define SS_CHECK_INVARIANTS() ((void)0)
#endif
