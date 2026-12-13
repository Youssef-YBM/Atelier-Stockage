// =============================================================================
//  C8 — Data race sur un objet partagé
// =============================================================================
//  BUG  : deux threads appellent put() sur le MÊME TreeStorage sans
//         synchronisation. std::map n'est pas thread-safe en écriture : les
//         rééquilibrages simultanés corrompent l'arbre (taille fausse, crash,
//         boucle infinie…). C'est un comportement indéfini.
//  Outil: ThreadSanitizer (-fsanitize=thread, Linux) → "WARNING: ThreadSanitizer: data race".
//  FIX  : SynchronizedStorage, un enrobage avec std::shared_mutex :
//         * écritures (put, erase) : verrou EXCLUSIF (unique_lock) ;
//         * lectures (find, size)  : verrou PARTAGÉ (shared_lock), donc
//           plusieurs lecteurs peuvent lire en parallèle ;
//         * find() renvoie une COPIE : un pointeur observateur pourrait être
//           invalidé par un autre thread juste après la sortie du verrou.
// =============================================================================
#include "storage/SampleData.hpp"
#include "storage/TreeStorage.hpp"

#include <atomic>
#include <iostream>
#include <mutex>
#include <optional>
#include <random>
#include <shared_mutex>
#include <thread>
#include <vector>

using namespace storage;

namespace {

constexpr int kPerThread = 20'000;

Sensor sample(int id) {
    static thread_local std::mt19937_64 rng(1);
    return makeSampleSensor(id, rng);
}

} // namespace

#ifdef AUDIT_BUG
int main() {
    std::cout << "[C8 BUG] 2 threads ecrivent dans le meme TreeStorage sans verrou\n" << std::flush;
    TreeStorage st;
    std::thread even([&] { for (int i = 1; i <= kPerThread; ++i) st.put(sample(2 * i)); });
    std::thread odd([&]  { for (int i = 1; i <= kPerThread; ++i) st.put(sample(2 * i - 1)); });
    even.join();
    odd.join();
    std::cout << "  taille = " << st.size() << " (attendu " << 2 * kPerThread
              << "), validate = " << std::boolalpha << st.validate() << '\n';
    return 0;
}
#else
namespace {

/// Accès concurrent sûr à une stratégie (lecteurs multiples, un seul écrivain).
class SynchronizedStorage {
public:
    bool put(const Sensor& s) {
        std::unique_lock lock(mutex_);   // exclusif
        return inner_.put(s);
    }
    bool erase(int id) {
        std::unique_lock lock(mutex_);
        return inner_.erase(id);
    }
    std::optional<Sensor> find(int id) const {
        std::shared_lock lock(mutex_);   // partagé
        if (const Sensor* p = inner_.get(id)) return *p;   // copie SOUS le verrou
        return std::nullopt;
    }
    std::size_t size() const {
        std::shared_lock lock(mutex_);
        return inner_.size();
    }
    bool validate() const {
        std::shared_lock lock(mutex_);
        return inner_.validate();
    }

private:
    mutable std::shared_mutex mutex_;
    TreeStorage               inner_;
};

} // namespace

int main() {
    std::cout << "[C8 FIX] SynchronizedStorage (std::shared_mutex)\n";
    SynchronizedStorage st;
    std::atomic<long> reads{0};

    std::thread even([&] { for (int i = 1; i <= kPerThread; ++i) st.put(sample(2 * i)); });
    std::thread odd([&]  { for (int i = 1; i <= kPerThread; ++i) st.put(sample(2 * i - 1)); });
    // Deux lecteurs concurrents pendant les écritures.
    std::vector<std::thread> readers;
    for (int r = 0; r < 2; ++r)
        readers.emplace_back([&] {
            for (int i = 1; i <= kPerThread; ++i)
                if (st.find(i)) reads.fetch_add(1, std::memory_order_relaxed);
        });

    even.join();
    odd.join();
    for (auto& t : readers) t.join();

    const bool ok = st.size() == 2 * kPerThread && st.validate();
    std::cout << "  taille = " << st.size() << " (attendu " << 2 * kPerThread << ")"
              << ", lectures reussies pendant l'ecriture = " << reads.load() << '\n'
              << (ok ? "OK\n" : "ECHEC\n");
    return ok ? 0 : 1;
}
#endif
