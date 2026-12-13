// =============================================================================
//  bench_main.cpp — Campagne de benchmarks B01–B10 (mesures RÉELLES)
// =============================================================================
//
//  PROTOCOLE (identique pour toutes les expériences)
//   * Build Release (-O2 -DNDEBUG), sans sanitizers et sans SS_PARANOID ; le
//     programme refuse de tourner en Debug.
//   * Jeux de données générés AVANT les zones chronométrées, avec une graine fixe.
//   * Clés insérées : 2, 4, …, 2N (paires). Clés absentes : 1, 3, …, 2N-1
//     (impaires), réparties dans tout l'intervalle, et pas seulement au-delà
//     du maximum.
//   * 1 répétition d'échauffement (non enregistrée), puis --reps répétitions
//     (10 par défaut, le sujet en exige au moins 7).
//   * L'ordre des 3 stratégies TOURNE à chaque répétition (Tree-Hash-Hybrid,
//     puis Hash-Hybrid-Tree…) pour répartir les effets de cache, de turbo et
//     de thermique.
//   * Chaque mesure calcule une somme de contrôle (checksum) comparée à la
//     valeur attendue (T10). Une mesure fausse est marquée valid=0.
//   * Thread épinglé sur un P-core et priorité haute (voir Platform.cpp).
//
//  FICHIERS PRODUITS (results/bench_AAAAMMJJ_HHMMSS/)
//   raw.csv      une ligne par mesure (écrite au fil de l'eau)
//   summary.csv  médiane, Q1, Q3, IQR, min, max, moyenne, écart-type par configuration
//   memory.csv   B09 : allocations et octets par stratégie et par niveau
//   timings.csv  durée réelle de chaque expérience pour chaque N
//   run_info.txt machine, OS, compilateur, options, horloge, début/fin, durée totale
//
//  USAGE
//   storage_bench                       campagne complète (1k, 10k, 100k, 1M ; 10 rép.)
//   storage_bench --quick               vérification rapide (1k, 10k ; 3 rép.)
//   storage_bench --sizes=1000,100000 --reps=7 --only=B01,B05 --seed=42 --no-pin
// =============================================================================
#include "BenchCommon.hpp"
#include "Platform.hpp"

#include "storage/CountingResource.hpp"
#include "storage/HashStorage.hpp"
#include "storage/HybridStorage.hpp"
#include "storage/SampleData.hpp"
#include "storage/StorageFactory.hpp"
#include "storage/TreeStorage.hpp"

#include <array>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <memory_resource>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#if defined(__GNUC__) || defined(__clang__)
#define BENCH_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define BENCH_NOINLINE __declspec(noinline)
#else
#define BENCH_NOINLINE
#endif

#ifndef SS_BUILD_TYPE
#define SS_BUILD_TYPE "inconnu"
#endif
#ifndef SS_CXX_FLAGS
#define SS_CXX_FLAGS "inconnues"
#endif

namespace fs = std::filesystem;
using namespace storage;
using namespace bench;

namespace {

constexpr std::array<StorageKind, 3> kKinds{StorageKind::Tree, StorageKind::Hash, StorageKind::Hybrid};

// Nombre de requêtes des expériences dont le coût dépend fortement de la
// stratégie (Hash : O(n) par intervalle). Ces valeurs sont FIXES pour tous
// les N : le résultat est exprimé en ns par requête.
constexpr std::size_t kNarrowQueries = 200;
constexpr std::size_t kWideQueries   = 20;
constexpr std::size_t kMixedOps      = 20'000;

// ============================================================ Temps / dates ==

std::string formatTime(std::chrono::system_clock::time_point tp, const char* fmt) {
    const std::time_t t = std::chrono::system_clock::to_time_t(tp);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[64];
    std::strftime(buf, sizeof buf, fmt, &tm);
    return buf;
}
std::string nowText() { return formatTime(std::chrono::system_clock::now(), "%Y-%m-%d %H:%M:%S"); }

/// Durée lisible : "MM:SS" ou "H:MM:SS".
std::string hms(double seconds) {
    const long s = static_cast<long>(seconds + 0.5);
    std::ostringstream os;
    os << std::setfill('0');
    if (s >= 3600) os << s / 3600 << ':' << std::setw(2) << (s % 3600) / 60 << ':' << std::setw(2) << s % 60;
    else           os << std::setw(2) << s / 60 << ':' << std::setw(2) << s % 60;
    return os.str();
}

// ============================================================ Configuration ==

struct Config {
    std::vector<std::size_t> sizes{1'000, 10'000, 100'000, 1'000'000};
    int  reps   = 10;
    int  warmup = 1;
    std::uint64_t seed = 42;
    std::set<std::string> only;      // vide = toutes les expériences
    fs::path outRoot = "results";
    bool pin        = true;
    bool allowDebug = false;

    [[nodiscard]] bool enabled(const std::string& code) const { return only.empty() || only.contains(code); }
};

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    for (std::string item; std::getline(ss, item, sep);)
        if (!item.empty()) out.push_back(item);
    return out;
}

Config parseArgs(int argc, char** argv) {
    Config c;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&](const char* prefix) { return a.substr(std::char_traits<char>::length(prefix)); };
        if (a == "--quick")              { c.sizes = {1'000, 10'000}; c.reps = 3; }
        else if (a == "--no-pin")        c.pin = false;
        else if (a == "--allow-debug")   c.allowDebug = true;
        else if (a.starts_with("--sizes=")) {
            c.sizes.clear();
            for (const auto& t : split(value("--sizes="), ',')) c.sizes.push_back(std::stoul(t));
        }
        else if (a.starts_with("--reps="))   c.reps = std::max(1, std::stoi(value("--reps=")));
        else if (a.starts_with("--seed="))   c.seed = std::stoull(value("--seed="));
        else if (a.starts_with("--out="))    c.outRoot = value("--out=");
        else if (a.starts_with("--only=")) { for (const auto& t : split(value("--only="), ',')) c.only.insert(t); }
        else { std::cerr << "option inconnue : " << a << '\n'; std::exit(2); }
    }
    return c;
}

/// Ordre des stratégies pour la répétition r (rotation).
std::array<StorageKind, 3> rotated(int r) {
    auto k = kKinds;
    std::rotate(k.begin(), k.begin() + ((r % 3) + 3) % 3, k.end());
    return k;
}

// ================================================================= Données ==

struct MixedOp {
    std::uint8_t type;   // 0 = get, 1 = put (remplacement), 2 = range étroit
    int          key;
};

/// Tout ce qui est préparé HORS chronomètre pour une taille N.
struct Dataset {
    std::size_t n = 0;
    std::vector<Sensor>        sensors;        // sensors[i].id = 2(i+1)
    std::vector<std::uint32_t> randomOrder;    // permutation des indices
    std::vector<std::uint32_t> ascOrder;       // 0, 1, …, n-1
    std::vector<std::uint32_t> descOrder;      // n-1, …, 0
    std::vector<int>           hitKeys;        // clés présentes, mélangées
    std::vector<int>           missKeys;       // clés absentes (impaires), mélangées
    std::vector<int>           narrowLo, wideLo;
    std::size_t                narrowK = 0, wideK = 0;
    std::vector<MixedOp>       mixed;
    std::uint64_t              sumIds = 0;     // somme de toutes les clés
    std::uint64_t              mixedExpected = 0;

    static int keyOf(std::size_t index) { return static_cast<int>(2 * (index + 1)); }

    static Dataset make(std::size_t n, std::uint64_t seed) {
        Dataset d;
        d.n = n;
        std::mt19937_64 rng(seed);
        d.sensors.reserve(n);
        for (std::size_t i = 0; i < n; ++i) d.sensors.push_back(makeSampleSensor(keyOf(i), rng));
        for (const auto& s : d.sensors) d.sumIds += static_cast<std::uint64_t>(s.id);

        d.randomOrder = shuffledIndices(n, seed + 1);
        d.ascOrder.resize(n);
        std::iota(d.ascOrder.begin(), d.ascOrder.end(), 0u);
        d.descOrder.assign(d.ascOrder.rbegin(), d.ascOrder.rend());

        const auto hp = shuffledIndices(n, seed + 2);
        const auto mp = shuffledIndices(n, seed + 3);
        d.hitKeys.reserve(n);
        d.missKeys.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            d.hitKeys.push_back(keyOf(hp[i]));
            d.missKeys.push_back(keyOf(mp[i]) - 1);   // impair : jamais inséré
        }

        // Intervalles : [lo, lo + 2(k-1)] contient exactement k clés.
        d.narrowK = std::min<std::size_t>(10, n);
        d.wideK   = std::max<std::size_t>(1, n / 10);
        std::mt19937_64 qr(seed + 4);
        for (std::size_t q = 0; q < kNarrowQueries; ++q) d.narrowLo.push_back(keyOf(qr() % (n - d.narrowK + 1)));
        for (std::size_t q = 0; q < kWideQueries; ++q)   d.wideLo.push_back(keyOf(qr() % (n - d.wideK + 1)));

        // Charge mixte : 80 % get, 15 % put (remplacement), 5 % range étroit.
        std::mt19937_64 mr(seed + 5);
        for (std::size_t i = 0; i < kMixedOps; ++i) {
            const auto roll  = mr() % 100;
            const auto index = static_cast<std::size_t>(mr() % n);
            if (roll < 80)      { d.mixed.push_back({0, keyOf(index)}); d.mixedExpected += 1; }
            else if (roll < 95) { d.mixed.push_back({1, static_cast<int>(index)}); }   // key = indice du capteur
            else {
                const auto start = static_cast<std::size_t>(mr() % (n - d.narrowK + 1));
                d.mixed.push_back({2, keyOf(start)});
                d.mixedExpected += d.narrowK;
            }
        }
        return d;
    }
};

// ================================================================ Recorder ==

class Recorder {
public:
    explicit Recorder(const fs::path& dir) : dir_(dir), raw_(dir / "raw.csv"), start_(Clock::now()) {
        raw_ << "experiment,strategy,variant,n,rep,ops,total_ns,ns_per_op,checksum,expected,valid\n";
    }

    /// Enregistre une mesure. Les répétitions d'échauffement (rep < 0) sont ignorées.
    void sample(const std::string& exp, std::string_view strategy, const std::string& variant,
                std::size_t n, int rep, std::size_t ops, std::uint64_t ns,
                std::uint64_t checksum, std::uint64_t expected) {
        const bool valid = (checksum == expected);
        if (!valid) {
            ++invalid_;
            std::cerr << "  !! CHECKSUM FAUX " << exp << ' ' << strategy << ' ' << variant << " n=" << n
                      << " : " << checksum << " au lieu de " << expected << '\n';
        }
        if (rep < 0) return;
        const double perOp = ops ? static_cast<double>(ns) / static_cast<double>(ops) : 0.0;
        raw_ << exp << ',' << strategy << ',' << variant << ',' << n << ',' << rep << ',' << ops << ','
             << ns << ',' << std::fixed << std::setprecision(3) << perOp << std::defaultfloat << ','
             << checksum << ',' << expected << ',' << (valid ? 1 : 0) << '\n';
        raw_.flush();   // résultat conservé même si la campagne est interrompue
        rows_[{exp, std::string(strategy), variant, n}].push_back(perOp);
        ++samples_;
    }

    void beginSpan(const std::string& exp, std::size_t n) {
        spanExp_ = exp; spanN_ = n; spanStartText_ = nowText(); spanStart_ = Clock::now();
        std::cout << '[' << hms(elapsedSec()) << "] " << std::left << std::setw(22) << exp
                  << " N=" << std::setw(8) << n << std::right << std::flush;
    }
    void endSpan() {
        const double s = std::chrono::duration<double>(Clock::now() - spanStart_).count();
        spans_.push_back({spanExp_, spanN_, spanStartText_, nowText(), s});
        std::cout << "  " << std::fixed << std::setprecision(2) << s << " s" << std::defaultfloat << '\n';
    }

    [[nodiscard]] double elapsedSec() const { return std::chrono::duration<double>(Clock::now() - start_).count(); }
    [[nodiscard]] int invalid() const noexcept { return invalid_; }
    [[nodiscard]] std::size_t samples() const noexcept { return samples_; }

    void writeSummary() const {
        std::ofstream f(dir_ / "summary.csv");
        f << "experiment,strategy,variant,n,reps,median_ns_per_op,q1,q3,iqr,min,max,mean,stddev,cv_percent\n";
        f << std::fixed << std::setprecision(3);
        for (const auto& [key, values] : rows_) {
            const Summary s = summarize(values);
            const auto& [exp, strategy, variant, n] = key;
            f << exp << ',' << strategy << ',' << variant << ',' << n << ',' << s.count << ',' << s.median
              << ',' << s.q1 << ',' << s.q3 << ',' << (s.q3 - s.q1) << ',' << s.min << ',' << s.max << ','
              << s.mean << ',' << s.stddev << ',' << (s.mean > 0 ? 100.0 * s.stddev / s.mean : 0.0) << '\n';
        }
    }

    void writeTimings() const {
        std::ofstream f(dir_ / "timings.csv");
        f << "experiment,n,started_at,ended_at,duration_s\n" << std::fixed << std::setprecision(3);
        for (const auto& s : spans_)
            f << s.exp << ',' << s.n << ',' << s.start << ',' << s.end << ',' << s.seconds << '\n';
    }

    /// Durée cumulée par expérience (tous N confondus), pour run_info.txt.
    [[nodiscard]] std::map<std::string, double> durationByExperiment() const {
        std::map<std::string, double> m;
        for (const auto& s : spans_) m[s.exp] += s.seconds;
        return m;
    }

private:
    using Key = std::tuple<std::string, std::string, std::string, std::size_t>;
    struct Span { std::string exp; std::size_t n; std::string start, end; double seconds; };

    fs::path                              dir_;
    std::ofstream                         raw_;
    Clock::time_point                     start_;
    std::map<Key, std::vector<double>>    rows_;
    std::vector<Span>                     spans_;
    std::string                           spanExp_, spanStartText_;
    std::size_t                           spanN_ = 0;
    Clock::time_point                     spanStart_;
    int                                   invalid_ = 0;
    std::size_t                           samples_ = 0;
};

// ================================================================ Helpers ==

template <class Body>
void repeat(const Config& c, Body&& body) {
    for (int r = -c.warmup; r < c.reps; ++r) body(r, rotated(r + c.warmup));
}

std::unique_ptr<IStorage> buildStorage(StorageKind k, const Dataset& d, StorageOptions opt = {}) {
    auto st = StorageFactory::create(k, opt);
    for (auto i : d.randomOrder) st->put(d.sensors[i]);
    return st;
}

// ===================================================== B01 : insertion ====

void benchInsert(const Config& c, const Dataset& d, Recorder& rec) {
    struct Variant { const char* name; const std::vector<std::uint32_t>* order; bool reserve; };
    const Variant variants[] = {{"random", &d.randomOrder, false},
                                {"ascending", &d.ascOrder, false},
                                {"descending", &d.descOrder, false},
                                {"random_reserve", &d.randomOrder, true}};   // Hash/Hybrid seulement
    for (const auto& v : variants) {
        repeat(c, [&](int r, auto kinds) {
            for (StorageKind k : kinds) {
                if (v.reserve && k == StorageKind::Tree) continue;   // reserve() n'existe pas pour un arbre
                auto st = StorageFactory::create(k, {.expectedSize = v.reserve ? d.n : 0});
                const auto ns = timeNs([&] { for (auto i : *v.order) st->put(d.sensors[i]); });
                rec.sample("B01_insert", toString(k), v.name, d.n, r, d.n, ns, st->size(), d.n);
            }   // destruction de `st` HORS chronomètre
        });
    }
}

// ============================================ B02 / B04 / B05 : lectures ==

void benchLookup(const Config& c, const Dataset& d, Recorder& rec,
                 const std::array<std::unique_ptr<IStorage>, 3>& built) {
    for (const bool hit : {true, false}) {
        const auto& keys = hit ? d.hitKeys : d.missKeys;
        repeat(c, [&](int r, auto kinds) {
            for (StorageKind k : kinds) {
                const IStorage& st = *built[static_cast<std::size_t>(k)];
                std::uint64_t sum = 0;
                const auto ns = timeNs([&] {
                    for (int key : keys)
                        if (const Sensor* p = st.get(key)) sum += static_cast<std::uint64_t>(p->id);
                    doNotOptimize(sum);
                });
                rec.sample("B02_lookup", toString(k), hit ? "hit" : "miss", d.n, r, keys.size(), ns, sum,
                           hit ? d.sumIds : 0);
            }
        });
    }
}

void benchTraversal(const Config& c, const Dataset& d, Recorder& rec,
                    const std::array<std::unique_ptr<IStorage>, 3>& built) {
    for (const bool ordered : {true, false}) {
        repeat(c, [&](int r, auto kinds) {
            for (StorageKind k : kinds) {
                const IStorage& st = *built[static_cast<std::size_t>(k)];
                std::uint64_t sum = 0;
                auto visit = [&](const Sensor& s) { sum += static_cast<std::uint64_t>(s.id); };
                const auto ns = timeNs([&] {
                    if (ordered) st.forEachOrdered(visit); else st.forEach(visit);
                    doNotOptimize(sum);
                });
                rec.sample("B04_traversal", toString(k), ordered ? "ordered" : "unordered", d.n, r, d.n,
                           ns, sum, d.sumIds);
            }
        });
    }
}

void benchRange(const Config& c, const Dataset& d, Recorder& rec,
                const std::array<std::unique_ptr<IStorage>, 3>& built) {
    for (const bool narrow : {true, false}) {
        const auto& los = narrow ? d.narrowLo : d.wideLo;
        const std::size_t k = narrow ? d.narrowK : d.wideK;
        repeat(c, [&](int r, auto kinds) {
            for (StorageKind kind : kinds) {
                const IStorage& st = *built[static_cast<std::size_t>(kind)];
                std::uint64_t count = 0;
                const auto ns = timeNs([&] {
                    for (int lo : los) count += st.range(lo, lo + static_cast<int>(2 * (k - 1))).size();
                    doNotOptimize(count);
                });
                rec.sample("B05_range", toString(kind), narrow ? "narrow" : "wide", d.n, r, los.size(), ns,
                           count, los.size() * k);
            }
        });
    }
}

// ===================================================== B03 : suppression ==

void benchErase(const Config& c, const Dataset& d, Recorder& rec) {
    for (const bool random : {true, false}) {
        repeat(c, [&](int r, auto kinds) {
            for (StorageKind k : kinds) {
                auto st = buildStorage(k, d);                // construction hors chronomètre
                const auto& order = random ? d.randomOrder : d.ascOrder;
                std::uint64_t removed = 0;
                const auto ns = timeNs([&] {
                    for (auto i : order) removed += st->erase(Dataset::keyOf(i)) ? 1 : 0;
                    doNotOptimize(removed);
                });
                rec.sample("B03_erase", toString(k), random ? "random" : "sequential", d.n, r, d.n, ns,
                           removed + st->size() /* doit valoir n et size 0 */, d.n);
            }
        });
    }
}

// ================================================== B06 : coût du Decorator ==

void benchDecorator(const Config& c, const Dataset& d, Recorder& rec) {
    for (const bool decorated : {false, true}) {
        const char* variant = decorated ? "decorated" : "plain";
        repeat(c, [&](int r, auto kinds) {
            for (StorageKind k : kinds) {
                auto st = StorageFactory::create(k, {.instrumented = decorated});
                const auto nsInsert = timeNs([&] { for (auto i : d.randomOrder) st->put(d.sensors[i]); });
                rec.sample("B06_decorator_insert", toString(k), variant, d.n, r, d.n, nsInsert, st->size(), d.n);

                std::uint64_t sum = 0;
                const auto nsGet = timeNs([&] {
                    for (int key : d.hitKeys)
                        if (const Sensor* p = st->get(key)) sum += static_cast<std::uint64_t>(p->id);
                    doNotOptimize(sum);
                });
                rec.sample("B06_decorator_get", toString(k), variant, d.n, r, d.n, nsGet, sum, d.sumIds);
            }
        });
    }
}

// ============================================ B07 : virtuel contre direct ==
//
//  "virtual" : appel via IStorage& (dispatch dynamique : lecture de la vtable,
//              puis appel indirect).
//  "direct"  : appel via le type concret (classes `final`), que le
//              compilateur DÉVIRTUALISE en appel direct.
//  Les deux fonctions sont noinline, pour que GCC ne puisse pas déduire le
//  type dynamique depuis l'appelant et dévirtualiser aussi la version "virtual".
//  Le corps de get() est dans la bibliothèque (.cpp) et n'est inlinable dans
//  aucun des deux cas : on mesure donc seulement le coût de l'indirection.

BENCH_NOINLINE std::uint64_t lookupVirtual(const IStorage& st, const std::vector<int>& keys) {
    std::uint64_t sum = 0;
    for (int key : keys)
        if (const Sensor* p = st.get(key)) sum += static_cast<std::uint64_t>(p->id);
    return sum;
}

template <class S>
BENCH_NOINLINE std::uint64_t lookupDirect(const S& st, const std::vector<int>& keys) {
    std::uint64_t sum = 0;
    for (int key : keys)
        if (const Sensor* p = st.S::get(key)) sum += static_cast<std::uint64_t>(p->id);   // appel qualifié = non virtuel
    return sum;
}

template <class S>
void dispatchFor(const Config& c, const Dataset& d, Recorder& rec, StorageKind k, int r) {
    S st;
    for (auto i : d.randomOrder) st.put(d.sensors[i]);
    // Passe de chauffe NON mesurée : sans elle, la première variante mesurée
    // paierait seule le cache froid juste après le remplissage (biais observé
    // lors d'un premier essai). L'ordre des deux variantes alterne ensuite à
    // chaque répétition.
    doNotOptimize(lookupDirect(st, d.hitKeys));
    std::uint64_t s1 = 0, s2 = 0, nsV = 0, nsD = 0;
    auto measureV = [&] { nsV = timeNs([&] { s1 = lookupVirtual(st, d.hitKeys); doNotOptimize(s1); }); };
    auto measureD = [&] { nsD = timeNs([&] { s2 = lookupDirect(st, d.hitKeys); doNotOptimize(s2); }); };
    if (((r % 2) + 2) % 2 == 0) { measureV(); measureD(); }
    else                        { measureD(); measureV(); }
    rec.sample("B07_dispatch", toString(k), "virtual", d.n, r, d.n, nsV, s1, d.sumIds);
    rec.sample("B07_dispatch", toString(k), "direct", d.n, r, d.n, nsD, s2, d.sumIds);
    (void)c;
}

void benchDispatch(const Config& c, const Dataset& d, Recorder& rec) {
    repeat(c, [&](int r, auto kinds) {
        for (StorageKind k : kinds) {
            switch (k) {
                case StorageKind::Tree:   dispatchFor<TreeStorage>(c, d, rec, k, r); break;
                case StorageKind::Hash:   dispatchFor<HashStorage>(c, d, rec, k, r); break;
                case StorageKind::Hybrid: dispatchFor<HybridStorage>(c, d, rec, k, r); break;
            }
        }
    });
}

// ================================================== B08 : allocateurs pmr ==

std::unique_ptr<std::pmr::memory_resource> makeResource(const std::string& name) {
    if (name == "pool")      return std::make_unique<std::pmr::unsynchronized_pool_resource>();
    if (name == "monotonic") return std::make_unique<std::pmr::monotonic_buffer_resource>();
    return nullptr;   // "new_delete" : ressource globale, rien à posséder
}

void benchAllocators(const Config& c, const Dataset& d, Recorder& rec) {
    for (const std::string resName : {"new_delete", "pool", "monotonic"}) {
        repeat(c, [&](int r, auto kinds) {
            for (StorageKind k : kinds) {
                // ORDRE (cas C5) : la ressource est créée AVANT le stockage, et
                // détruite APRÈS lui.
                auto res = makeResource(resName);
                std::pmr::memory_resource* mr = res ? res.get() : std::pmr::new_delete_resource();
                auto st = StorageFactory::create(k, {.resource = mr});
                const auto nsIns = timeNs([&] { for (auto i : d.randomOrder) st->put(d.sensors[i]); });
                const std::size_t size = st->size();
                // Destruction : stockage (rend les nœuds) puis ressource (rend
                // ses gros blocs au système, pour pool et monotonic).
                const auto nsDes = timeNs([&] { st.reset(); res.reset(); });
                rec.sample("B08_alloc_insert", toString(k), resName, d.n, r, d.n, nsIns, size, d.n);
                rec.sample("B08_alloc_destroy", toString(k), resName, d.n, r, d.n, nsDes, size, d.n);
            }
        });
    }
}

// ============================================ B09 : mémoire (non chronométré) ==

void benchMemory(const Dataset& d, std::ofstream& out) {
    for (StorageKind k : kKinds) {
        // (a) Ce que demande le conteneur : CountingResource devant new/delete.
        {
            CountingResource front;
            auto st = buildStorage(k, d, {.resource = &front});
            const auto& s = front.stats();
            out << toString(k) << ',' << d.n << ",a_container," << s.allocs << ',' << s.deallocs << ','
                << s.bytesTotal << ',' << s.bytesLive << ',' << s.peakLive << ','
                << std::fixed << std::setprecision(2) << static_cast<double>(s.bytesLive) / static_cast<double>(d.n)
                << std::defaultfloat << '\n';
        }
        // (b) Ce que le pool demande au système : CountingResource derrière le pool.
        {
            CountingResource back;                                  // déclarée avant le pool (C5)
            std::pmr::unsynchronized_pool_resource pool(&back);
            auto st = buildStorage(k, d, {.resource = &pool});
            const auto& s = back.stats();
            out << toString(k) << ',' << d.n << ",b_pool_upstream," << s.allocs << ',' << s.deallocs << ','
                << s.bytesTotal << ',' << s.bytesLive << ',' << s.peakLive << ','
                << std::fixed << std::setprecision(2) << static_cast<double>(s.bytesLive) / static_cast<double>(d.n)
                << std::defaultfloat << '\n';
        }
        // (c) Empreinte du processus : variation de la mémoire privée (OS).
        //     Limite : le tas peut réutiliser de la mémoire libérée plus tôt,
        //     donc la variation peut sous-estimer le coût réel.
        {
            const std::size_t before = processPrivateBytes();
            auto st = buildStorage(k, d);
            const std::size_t after = processPrivateBytes();
            const std::size_t delta = after > before ? after - before : 0;
            out << toString(k) << ',' << d.n << ",c_process_private,,,," << delta << ",,"
                << std::fixed << std::setprecision(2) << static_cast<double>(delta) / static_cast<double>(d.n)
                << std::defaultfloat << '\n';
        }
    }
    out.flush();
}

// ===================================================== B10 : charge mixte ==

void benchMixed(const Config& c, const Dataset& d, Recorder& rec,
                const std::array<std::unique_ptr<IStorage>, 3>& built) {
    repeat(c, [&](int r, auto kinds) {
        for (StorageKind k : kinds) {
            IStorage& st = *built[static_cast<std::size_t>(k)];
            std::uint64_t check = 0;
            const auto ns = timeNs([&] {
                for (const MixedOp& op : d.mixed) {
                    switch (op.type) {
                        case 0: if (st.get(op.key)) ++check; break;
                        case 1: st.put(d.sensors[static_cast<std::size_t>(op.key)]); break;   // remplacement
                        default:
                            check += st.range(op.key, op.key + static_cast<int>(2 * (d.narrowK - 1))).size();
                    }
                }
                doNotOptimize(check);
            });
            rec.sample("B10_mixed", toString(k), "80get_15put_5range", d.n, r, d.mixed.size(), ns, check,
                       d.mixedExpected);
        }
    });
}

// ================================================ Calibration de l'horloge ==

struct ClockCalibration { double periodNs; double minTickNs; double nowCostNs; };

ClockCalibration calibrateClock() {
    ClockCalibration cal{};
    cal.periodNs = 1e9 * static_cast<double>(Clock::period::num) / static_cast<double>(Clock::period::den);
    // Plus petit écart non nul observé entre deux lectures consécutives.
    double minTick = 1e18;
    for (int i = 0; i < 200'000; ++i) {
        const auto a = Clock::now();
        auto b       = Clock::now();
        while (b == a) b = Clock::now();
        minTick = std::min(minTick, std::chrono::duration<double, std::nano>(b - a).count());
    }
    cal.minTickNs = minTick;
    // Coût moyen d'un appel à now() : c'est le surcoût minimal du Decorator.
    constexpr int kCalls = 2'000'000;
    Clock::time_point sink{};
    const auto ns = timeNs([&] { for (int i = 0; i < kCalls; ++i) { sink = Clock::now(); doNotOptimize(sink); } });
    cal.nowCostNs = static_cast<double>(ns) / kCalls;
    return cal;
}

} // namespace

// ==================================================================== main ==

int main(int argc, char** argv) {
    const Config cfg = parseArgs(argc, argv);

#ifndef NDEBUG
    if (!cfg.allowDebug) {
        std::cerr << "Refus : build Debug (assertions actives). Compiler en Release :\n"
                     "  cmake --preset release && cmake --build --preset release\n"
                     "(ou --allow-debug pour un simple essai : mesures NON representatives)\n";
        return 2;
    }
#endif

    const auto wallStart  = std::chrono::system_clock::now();
    const auto steadyStart = Clock::now();
    const std::string pinInfo = pinToPerformanceCore(cfg.pin);
    const MachineInfo machine = collectMachineInfo();

    const fs::path dir = cfg.outRoot / ("bench_" + formatTime(wallStart, "%Y%m%d_%H%M%S"));
    fs::create_directories(dir);

    std::cout << "=== Benchmarks moteur de stockage ===\n";
    for (const auto& [k, v] : machine.fields) std::cout << "  " << std::left << std::setw(28) << k << v << '\n';
    std::cout << std::right << "  epinglage : " << pinInfo << '\n';
    if (!onAcPower()) std::cout << "  ATTENTION : machine sur BATTERIE, les mesures seront degradees.\n";

    std::cout << "  calibration de steady_clock..." << std::flush;
    const ClockCalibration cal = calibrateClock();
    std::cout << " periode " << cal.periodNs << " ns, plus petit pas observe " << cal.minTickNs
              << " ns, cout de now() " << cal.nowCostNs << " ns\n";

    // ---- run_info.txt : en-tête écrit TOUT DE SUITE (utile même si interrompu)
    std::ofstream info(dir / "run_info.txt");
    auto line = [&](const std::string& k, const std::string& v) {
        info << std::left << std::setw(32) << k << ": " << v << '\n';
    };
    info << "=== Campagne de benchmarks : moteur de stockage capteurs ===\n\n[Machine]\n";
    for (const auto& [k, v] : machine.fields) line(k, v);
    info << "\n[Compilation]\n";
    line("compilateur", __VERSION__);
    line("standard C++", std::to_string(__cplusplus));
    line("type de build", SS_BUILD_TYPE);
    line("options", SS_CXX_FLAGS);
#ifdef NDEBUG
    line("NDEBUG", "defini (assertions desactivees)");
#endif
    info << "\n[Horloge std::chrono::steady_clock]\n";
    line("periode declaree (ns)", std::to_string(cal.periodNs));
    line("plus petit pas observe (ns)", std::to_string(cal.minTickNs));
    line("cout moyen de now() (ns)", std::to_string(cal.nowCostNs));
    line("is_steady", Clock::is_steady ? "oui" : "non");
    info << "\n[Protocole]\n";
    {
        std::ostringstream sz;
        for (auto n : cfg.sizes) sz << n << ' ';
        line("tailles N", sz.str());
    }
    line("repetitions", std::to_string(cfg.reps) + " (+" + std::to_string(cfg.warmup) + " echauffement non enregistre)");
    line("graine", std::to_string(cfg.seed));
    line("cles inserees / absentes", "paires 2..2N / impaires 1..2N-1");
    line("ordre des strategies", "rotation a chaque repetition");
    line("requetes intervalle", std::to_string(kNarrowQueries) + " etroites (k=10), " +
                                    std::to_string(kWideQueries) + " larges (k=N/10)");
    line("charge mixte B10", std::to_string(kMixedOps) + " ops : 80% get, 15% put, 5% range etroit");
    line("epinglage", pinInfo);
    line("sizeof(Sensor) (octets)", std::to_string(sizeof(Sensor)));
    line("debut", formatTime(wallStart, "%Y-%m-%d %H:%M:%S"));
    info.flush();

    Recorder rec(dir);
    std::ofstream memory(dir / "memory.csv");
    memory << "strategy,n,level,allocs,deallocs,bytes_total,bytes_live,peak_live,bytes_per_element\n";

    auto run = [&](const std::string& code, const std::string& exp, std::size_t n, auto&& fn) {
        if (!cfg.enabled(code)) return;
        rec.beginSpan(exp, n);
        fn();
        rec.endSpan();
    };

    for (std::size_t n : cfg.sizes) {
        std::cout << "\n--- N = " << n << " ---\n";
        rec.beginSpan("dataset_generation", n);
        const Dataset d = Dataset::make(n, cfg.seed);
        rec.endSpan();

        run("B01", "B01_insert", n, [&] { benchInsert(cfg, d, rec); });
        run("B03", "B03_erase", n, [&] { benchErase(cfg, d, rec); });

        // Les lectures (B02, B04, B05) et la charge mixte (B10) réutilisent les
        // mêmes 3 stockages, construits une fois pour ce N (hors chronomètre).
        const bool needBuilt = cfg.enabled("B02") || cfg.enabled("B04") || cfg.enabled("B05") || cfg.enabled("B10");
        if (needBuilt) {
            std::array<std::unique_ptr<IStorage>, 3> built;
            rec.beginSpan("build_read_storages", n);
            for (StorageKind k : kKinds) built[static_cast<std::size_t>(k)] = buildStorage(k, d);
            rec.endSpan();
            run("B02", "B02_lookup", n, [&] { benchLookup(cfg, d, rec, built); });
            run("B04", "B04_traversal", n, [&] { benchTraversal(cfg, d, rec, built); });
            run("B05", "B05_range", n, [&] { benchRange(cfg, d, rec, built); });
            run("B10", "B10_mixed", n, [&] { benchMixed(cfg, d, rec, built); });
        }

        run("B06", "B06_decorator", n, [&] { benchDecorator(cfg, d, rec); });
        run("B07", "B07_dispatch", n, [&] { benchDispatch(cfg, d, rec); });
        run("B08", "B08_allocators", n, [&] { benchAllocators(cfg, d, rec); });
        run("B09", "B09_memory", n, [&] { benchMemory(d, memory); });
    }

    rec.writeSummary();
    rec.writeTimings();

    // ---- Fin : durées réelles
    const double total = std::chrono::duration<double>(Clock::now() - steadyStart).count();
    info << "\n[Durees reelles]\n";
    line("fin", nowText());
    line("duree totale", hms(total) + "  (" + std::to_string(total / 60.0) + " min)");
    for (const auto& [exp, s] : rec.durationByExperiment())
        line("  " + exp, hms(s) + "  (" + std::to_string(s) + " s)");
    line("pic working set (Mio)", std::to_string(processPeakWorkingSet() / (1024 * 1024)));
    line("alimentation a la fin", onAcPower() ? "secteur" : "BATTERIE");
    info << "\n[Resultat]\n";
    line("mesures enregistrees", std::to_string(rec.samples()));
    line("checksums faux (T10)", std::to_string(rec.invalid()));

    // Pointeur vers la dernière campagne (utilisé par scripts/plot.py).
    std::ofstream(cfg.outRoot / "latest.txt") << dir.string() << '\n';

    std::cout << "\nTermine en " << hms(total) << " (" << std::fixed << std::setprecision(1) << total / 60.0
              << " min). " << rec.samples() << " mesures, " << rec.invalid() << " checksum(s) faux.\n"
              << "Resultats : " << dir.string() << '\n';
    return rec.invalid() == 0 ? 0 : 1;
}
