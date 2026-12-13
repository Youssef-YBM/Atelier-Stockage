// =============================================================================
//  StorageEngine.cpp
// =============================================================================
#include "storage/StorageEngine.hpp"

#include "storage/Errors.hpp"
#include "storage/Validator.hpp"

#include <algorithm>

namespace storage {

namespace {
bool byId(const Sensor& a, const Sensor& b) noexcept { return a.id < b.id; }
} // namespace

StorageEngine::StorageEngine(StorageKind kind, StorageOptions opt)
    : kind_(kind), opt_(opt), storage_(StorageFactory::create(kind, opt)) {}

// ------------------------------------------------------------------- CRUD ---

void StorageEngine::add(const Sensor& s) {
    Validator::check(s);   // lève AVANT toute modification
    storage_->add(s);      // lève DuplicateKeyError, sans rien modifier
}

bool StorageEngine::put(const Sensor& s) {
    Validator::check(s);
    return storage_->put(s);
}

std::optional<Sensor> StorageEngine::find(int id) const {
    if (const Sensor* p = storage_->get(id)) return *p;   // copie, puis plus aucun lien
    return std::nullopt;
}

bool StorageEngine::contains(int id) const {
    return storage_->get(id) != nullptr;
}

void StorageEngine::update(int id, const SensorPatch& patch) {
    // Schéma « copier, modifier, valider, publier » (garantie forte) :
    const Sensor* current = storage_->get(id);
    if (!current) throw KeyNotFoundError(id);
    Sensor next = applyPatch(*current, patch);   // `current` est utilisé AVANT
    Validator::check(next);                      // toute mutation : il est encore valide
    storage_->update(next);                      // seule étape qui modifie
}

bool StorageEngine::remove(int id) {
    return storage_->erase(id);
}

// ------------------------------------------------------------ Consultation ---

std::vector<Sensor> StorageEngine::all() const {
    std::vector<Sensor> out;
    out.reserve(storage_->size());
    storage_->forEach([&](const Sensor& s) { out.push_back(s); });
    return out;
}

std::vector<Sensor> StorageEngine::allOrdered() const {
    std::vector<Sensor> out;
    out.reserve(storage_->size());
    storage_->forEachOrdered([&](const Sensor& s) { out.push_back(s); });
    return out;
}

std::vector<Sensor> StorageEngine::range(int lo, int hi) const {
    // range() de la stratégie renvoie des ids, et non des pointeurs : l'appel
    // à get() se fait juste après, sans aucune mutation entre les deux.
    std::vector<Sensor> out;
    for (int id : storage_->range(lo, hi))
        if (const Sensor* p = storage_->get(id)) out.push_back(*p);
    return out;
}

std::vector<Sensor> StorageEngine::filter(const SensorFilter& f) const {
    // Un filtre doit examiner tous les éléments : forEach (le parcours le plus
    // rapide pour la stratégie) suivi d'un tri des SEULS résultats. C'est moins
    // cher que forEachOrdered sur HashStorage, qui trierait tout.
    std::vector<Sensor> out;
    storage_->forEach([&](const Sensor& s) {
        if (f.type && s.type != *f.type) return;
        if (f.active && s.active != *f.active) return;
        if (f.location && s.location != *f.location) return;
        out.push_back(s);
    });
    std::sort(out.begin(), out.end(), byId);   // résultat déterministe
    return out;
}

SensorStats StorageEngine::stats() const {
    SensorStats st;
    double sumValue = 0, sumSpeed = 0, sumFlow = 0, sumOcc = 0;
    storage_->forEach([&](const Sensor& s) {
        ++st.total;
        (s.active ? st.active : st.inactive)++;
        sumValue += s.value;
        sumSpeed += s.speed;
        sumFlow  += s.flow;
        sumOcc   += s.occupancy;
    });
    if (st.total > 0) {   // pas de division par zéro sur un moteur vide
        const auto n     = static_cast<double>(st.total);
        st.meanValue     = sumValue / n;
        st.meanSpeed     = sumSpeed / n;
        st.meanFlow      = sumFlow / n;
        st.meanOccupancy = sumOcc / n;
    }
    return st;
}

// ---------------------------------------------------------------- Gestion ---

void StorageEngine::reset() {
    // F10 « vider ET libérer » : clear() rend les nœuds, mais unordered_map
    // garde son tableau de buckets. On remplace donc la stratégie par une
    // instance neuve, et l'ancienne est détruite ENTIÈREMENT par unique_ptr.
    // Si create() lève, storage_ n'a pas encore été touché (garantie forte).
    StorageOptions fresh = opt_;
    fresh.expectedSize   = 0;   // pas de reserve() sur un moteur vide
    storage_ = StorageFactory::create(kind_, fresh);
}

void StorageEngine::switchStrategy(StorageKind kind) {
    if (kind == kind_) return;

    // 1. Construire la nouvelle stratégie À CÔTÉ de l'ancienne.
    StorageOptions next = opt_;
    next.expectedSize   = storage_->size();   // reserve() : aucun rehash pendant la copie
    std::unique_ptr<IStorage> fresh = StorageFactory::create(kind, next);

    // 2. Copier tous les enregistrements. Si une exception survient ici
    //    (bad_alloc…), `fresh` est détruit automatiquement et l'ancien moteur
    //    reste INTACT : c'est la garantie forte (T07).
    storage_->forEach([&](const Sensor& s) { fresh->add(s); });

    // 3. Vérifier avant de publier.
    if (fresh->size() != storage_->size() || !fresh->validate())
        throw InvariantViolation("migration de strategie incoherente");

    // 4. Publier : le déplacement de unique_ptr est noexcept. L'ancienne
    //    stratégie est détruite ici, à la sortie de l'affectation.
    storage_ = std::move(fresh);
    kind_    = kind;
}

} // namespace storage
