// =============================================================================
//  BenchCommon.hpp — Outils de mesure : horloge, anti-optimisation, stats, données
// =============================================================================
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <random>
#include <vector>

namespace bench {

/// Horloge imposée par le sujet : monotone, jamais ajustée par le système.
using Clock = std::chrono::steady_clock;

/// Durée d'exécution de f() en nanosecondes.
template <class F>
std::uint64_t timeNs(F&& f) {
    const auto t0 = Clock::now();
    f();
    const auto t1 = Clock::now();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
}

/// Empêche le compilateur de supprimer un calcul dont le résultat n'est pas
/// utilisé. Sans cela, en -O2, une boucle de get() sans effet visible peut
/// être éliminée, et on mesurerait 0 ns. Le résultat est aussi vérifié
/// (checksum, T10), ce qui prouve que le travail a bien été fait.
template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : "r,m"(value) : "memory");
#else
    static volatile const void* sink;
    sink = &value;
    std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
}

/// Permutation aléatoire de [0, n) : mélange de Fisher-Yates.
/// On utilise rng() % (i+1) plutôt que std::uniform_int_distribution, car
/// mt19937_64 est normalisé mais pas les distributions. Le jeu de clés est
/// donc IDENTIQUE avec GCC, Clang et MSVC pour une même graine. Le biais du
/// modulo est d'environ n / 2^64, donc négligeable.
inline std::vector<std::uint32_t> shuffledIndices(std::size_t n, std::uint64_t seed) {
    std::vector<std::uint32_t> v(n);
    std::iota(v.begin(), v.end(), 0u);
    std::mt19937_64 rng(seed);
    for (std::size_t i = n; i > 1; --i) {
        const std::size_t j = static_cast<std::size_t>(rng() % i);
        std::swap(v[i - 1], v[j]);
    }
    return v;
}

/// Statistiques d'une série de répétitions.
struct Summary {
    double median = 0, q1 = 0, q3 = 0, min = 0, max = 0, mean = 0, stddev = 0;
    std::size_t count = 0;
};

/// Quantile par interpolation linéaire (même méthode que numpy, par défaut).
inline double quantile(const std::vector<double>& sorted, double q) {
    if (sorted.empty()) return 0.0;
    const double pos  = q * static_cast<double>(sorted.size() - 1);
    const auto   lo   = static_cast<std::size_t>(std::floor(pos));
    const auto   hi   = std::min(lo + 1, sorted.size() - 1);
    const double frac = pos - static_cast<double>(lo);
    return sorted[lo] + frac * (sorted[hi] - sorted[lo]);
}

inline Summary summarize(std::vector<double> v) {
    Summary s;
    s.count = v.size();
    if (v.empty()) return s;
    std::sort(v.begin(), v.end());
    s.min    = v.front();
    s.max    = v.back();
    s.median = quantile(v, 0.50);
    s.q1     = quantile(v, 0.25);
    s.q3     = quantile(v, 0.75);
    s.mean   = std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
    double acc = 0;
    for (double x : v) acc += (x - s.mean) * (x - s.mean);
    s.stddev = v.size() > 1 ? std::sqrt(acc / static_cast<double>(v.size() - 1)) : 0.0;
    return s;
}

} // namespace bench
