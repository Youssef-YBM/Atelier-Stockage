# Moteur de stockage en mémoire pour capteurs (C++20)
**Auteur : ERRAMI YOUSSEF** — Projet C++ avancé, 4ᵉ année Génie Logiciel
**Machine de référence :** MSI Stealth GS66, Intel Core i7-12700H (14 cœurs = 6 P-cores + 8 E-cores, 20 threads), 16 Go DDR5, NVIDIA RTX 3070 Ti 8 Go, Windows 11 Pro

> Ce guide fusionne les deux cahiers des charges reçus : la **version simplifiée** (Sensor complet, F01–F12, T01–T10, B01–B06) et la **version avancée** (3 stratégies dont HybridStorage, std::pmr, audit mémoire C1–C8, 7 répétitions, médiane + dispersion). On vise la version avancée. Elle contient la version simplifiée, donc un seul projet couvre les deux barèmes.

---

## 1. Buts du projet

### 1.1 Objectif global
Concevoir un **moteur clé-valeur en mémoire**, modulaire, sûr et **mesurable**, qui stocke les dernières mesures de capteurs connectés et permet :
- des recherches exactes rapides par identifiant,
- des mises à jour fréquentes,
- des parcours ordonnés et des recherches par intervalle d'identifiants.

Le cahier des charges insiste : *« ce n'est pas seulement un CRUD »*. Il faut **expliquer, tester et comparer** les choix algorithmiques, architecturaux et mémoire, avec des **mesures réelles** (aucune valeur inventée).

### 1.2 Objectifs pédagogiques (ce que le correcteur vérifie)
| Axe | Ce qu'il faut démontrer |
|---|---|
| STL | `std::map` (arbre rouge-noir, O(log n), ordonné) contre `std::unordered_map` (hachage, O(1) moyen, non ordonné) contre **Hybride à deux index** |
| Design Patterns | Strategy, Factory, Facade, Decorator, chacun **justifié** avec ses compromis |
| Mémoire | RAII, `unique_ptr`, `shared_ptr`/`weak_ptr`, durée de vie, aucun `new`/`delete` dans la logique métier |
| Itérateurs | Invalidations après `insert`, `erase`, `rehash`, `clear`, destruction |
| Exceptions | Garantie forte, rollback, invariants préservés après injection de fautes |
| Allocateurs | `std::pmr` : ressource standard contre `unsynchronized_pool_resource` (+ `monotonic_buffer_resource`), ressource **instrumentée** |
| Qualité | Tests unitaires, ASan/UBSan, benchmarks reproductibles, CMake, README |

### 1.3 Barème (version avancée, /20)
UML 2 · Patterns 3 · **3 stratégies 4** · RAII/lifetime 2 · Exceptions/invariants 2 · Allocateurs 2 · Tests 2 · Benchmarks 2 · Rapport/soutenance 1.
→ Les extensions **ne compensent pas** un manque dans l'obligatoire.

---

## 2. Choix techniques globaux (à justifier dans le rapport)

| Choix | Décision | Justification |
|---|---|---|
| Langage | C++20 | Exigé. On utilise `concepts`, `std::span`, `<ranges>` et `std::pmr` |
| Build | CMake ≥ 3.20, presets `Debug`, `Release`, `Asan` | Exigé, reproductible, multi-compilateur |
| Compilateur bench | **MSVC 2022 (/O2)** ou **GCC 13 MinGW (-O2)**, natif Windows | Mesures sans couche de virtualisation |
| Compilateur sanitizers | **WSL2 Ubuntu + GCC 13 / Clang 17** | MSVC n'a qu'ASan : pas d'UBSan, pas de LeakSanitizer, pas de TSan (utile pour C8) |
| Tests | **GoogleTest** via `FetchContent` | Intégré à CTest, fixtures paramétrées sur les 3 stratégies |
| Bench | **Harnais maison** basé sur `std::chrono::steady_clock` | Exigé par le sujet ; contrôle total sur les répétitions, la médiane et l'export CSV |
| Graphiques | Python 3 + pandas + matplotlib, lisant les CSV bruts | Séparation entre mesure et analyse ; graphiques regénérables |
| UML | PlantUML ou Mermaid | Diagrammes versionnés avec le code |

### 2.1 Spécificités de la machine (section « Protocole expérimental » du rapport)
- **Architecture hybride Alder Lake (P-cores et E-cores)** : c'est **la** source principale de variance. Un thread qui migre d'un P-core vers un E-core peut changer les temps de manière importante. **Épingler le benchmark sur un P-core** : `SetThreadAffinityMask(GetCurrentThread(), 1)` (le processeur logique 0 est un P-core sur le 12700H) ou `start /affinity 1 bench.exe`.
- Priorité haute : `SetPriorityClass(HIGH_PRIORITY_CLASS)`.
- **Secteur branché**, mode de gestion d'énergie « Performances optimales » de Windows, profil **MSI Center → Extreme Performance**, autres applications fermées.
- **Turbo Boost et thermique** : le GS66 est un châssis fin, donc le throttling est possible sur les longues séries. Faire une passe de *warm-up*, puis alterner l'ordre des stratégies entre les répétitions.
- **RTX 3070 Ti non utilisée** : la charge est liée au CPU et surtout à la latence mémoire (pointer-chasing dans les arbres et les buckets). Un GPU n'apporterait rien pour des accès unitaires. Le dire explicitement montre que le choix est réfléchi.
- **16 Go DDR5** : largement suffisant pour 1 000 000 d'enregistrements avec les 3 stratégies. On fait donc **aussi le palier 1M**, que le sujet propose « si les ressources le permettent ».
- Noter dans le rapport : version de l'OS, compilateur et version, flags, date, nombre de répétitions, graine RNG.

---

## 3. Architecture

```
Application console (menu / CLI)
        │
        ▼
StorageEngine  ◄── Facade : API unique, validation, migration de stratégie
        │ possède unique_ptr<IStorage>
        ▼
IStorage (interface Strategy)
   ├── TreeStorage    : std::pmr::map<int, Sensor>
   ├── HashStorage    : std::pmr::unordered_map<int, Sensor>
   ├── HybridStorage  : index propriétaire + index secondaire non propriétaire
   └── InstrumentedStorage (Decorator) : enveloppe n'importe quel IStorage
StorageFactory  ──► crée la stratégie + l'éventuel Decorator, renvoie unique_ptr<IStorage>
CountingResource : std::pmr::memory_resource instrumentée (compteurs d'allocations)
```

### 3.1 Modèle de données (fusion des deux sujets)
```cpp
struct Sensor {
    int           id;          // > 0, unique
    std::string   name;        // non vide, ≤ 64 caractères
    std::string   location;    // non vide
    std::string   type;        // ∈ {"speed","flow","occupancy","mixed"} par exemple
    double        speed;       // [0, 300] km/h, fini (pas de NaN/Inf)
    double        flow;        // [0, 10000] véhicules/h
    double        occupancy;   // [0, 100] %
    double        value;       // dernière mesure principale (compatibilité avec le sujet simplifié)
    std::int64_t  timestamp;   // ≥ 0, epoch en ms
    bool          active;
};
```
- `Validator::check(const Sensor&)` lève `InvalidSensorError` (dérivée de `std::invalid_argument`) **avant** toute modification des index.
- Hiérarchie d'exceptions : `StorageError` → `KeyNotFoundError`, `DuplicateKeyError`, `InvalidSensorError`, `InvariantViolation`.

### 3.2 Contrat de `IStorage` (identique pour les 3 stratégies)
```cpp
class IStorage {
public:
    virtual ~IStorage() = default;
    virtual bool put(const Sensor& s) = 0;                         // F01 : insère ou remplace, renvoie true si insertion
    virtual void add(const Sensor& s) = 0;                         // F01 simplifié : lève DuplicateKeyError
    virtual const Sensor* get(int id) const = 0;                   // F02 : nullptr si absent (pointeur observateur)
    virtual void update(int id, const SensorPatch& p) = 0;         // F03 : lève KeyNotFoundError
    virtual bool erase(int id) = 0;                                // F04
    virtual std::vector<int> range(int lo, int hi) const = 0;      // F07 : inclusif ; lo > hi → vide
    virtual void forEachOrdered(FunctionRef<void(const Sensor&)>) const = 0; // F05/F06
    virtual std::size_t size() const noexcept = 0;
    virtual void clear() noexcept = 0;                             // F10
    virtual bool validate() const = 0;                             // F07 avancé : cohérence des index
    virtual std::string_view name() const noexcept = 0;
};
```
Complexités à documenter dans un tableau du rapport :

| Op | Tree | Hash | Hybrid |
|---|---|---|---|
| get | O(log n) | O(1) moy., O(n) pire | O(1) moy. (via hash) |
| put | O(log n) | O(1) amorti | O(log n) + O(1) |
| erase | O(log n) | O(1) moy. | O(log n) + O(1) |
| range [lo,hi] | O(log n + k) | **O(n)** + tri O(k log k) | O(log n + k) |
| parcours ordonné | O(n) | **O(n log n)** (copie des clés + tri) | O(n) |

### 3.3 HybridStorage : point clé de la note
- **Index propriétaire** : `std::pmr::unordered_map<int, Sensor> data_`. Les nœuds sont stables : **un rehash invalide les itérateurs, mais pas les pointeurs ni les références vers les éléments**. Les adresses restent donc stables.
- **Index secondaire** : `std::pmr::map<int, Sensor*> order_`, avec des pointeurs **non propriétaires** (observateurs).
- Aucune duplication de `Sensor`, pas de `unique_ptr` supplémentaire (on évite une allocation par élément). À justifier en comparant avec l'alternative `unordered_map<int, unique_ptr<Sensor>>`.
- **Invariants** (vérifiés par `validate()`) :
  1. `data_.size() == order_.size()`
  2. pour toute clé k de `order_` : `data_.contains(k)` **et** `order_[k] == &data_.at(k)`
- **Garantie forte de `put`** (insertion d'une nouvelle clé) :
  ```cpp
  auto [it, inserted] = data_.try_emplace(s.id, s);   // étape 1 (peut lever : rien n'a changé)
  if (!inserted) { it->second = s; return false; }    // remplacement : construire une copie puis la déplacer (noexcept) pour rester fort
  try {
      order_.emplace(s.id, &it->second);              // étape 2 (peut lever)
  } catch (...) {
      data_.erase(it);                                // rollback (erase ne lève pas)
      throw;
  }
  ```
- **Politique copie/déplacement** : `HybridStorage` est **non copiable** (`= delete`), sinon les pointeurs de `order_` désigneraient les objets de l'original. Il est déplaçable seulement si l'on vérifie que la ressource pmr suit (sinon `= delete` aussi, et on le documente).

### 3.4 Les patterns et leur justification
| Pattern | Rôle concret | Compromis à écrire |
|---|---|---|
| **Strategy** | `IStorage` permet d'échanger Tree, Hash et Hybrid à l'exécution (F11) | Coût d'un appel virtuel (mesuré en B06/abstractions) contre flexibilité |
| **Factory** | `StorageFactory::create(Kind, Options)` renvoie `std::unique_ptr<IStorage>` : propriété explicite, point unique de construction (ressource pmr, Decorator) | Un switch centralisé, à étendre pour chaque nouvelle stratégie |
| **Facade** | `StorageEngine` : validation, exceptions et migration ; le client ignore les index | Une couche de plus, mais une API stable |
| **Decorator** | `InstrumentedStorage` : compteurs (get, put, miss…) et latence par op, **sans toucher** aux stratégies | Surcoût de mesure (appel à `steady_clock`, environ 20 ns) : **à quantifier** (B06) |

**Migration (F11, T07)** : `switchStrategy(kind)` crée le nouveau moteur, y copie tout via `forEachOrdered`, vérifie `size()` et `validate()`, **puis** fait un `swap` des `unique_ptr`. En cas d'exception, l'ancien moteur reste intact : c'est la garantie forte.

### 3.5 Ressource mémoire instrumentée
```cpp
class CountingResource : public std::pmr::memory_resource {
    std::pmr::memory_resource* upstream_;
    std::size_t allocs_=0, deallocs_=0, bytesTotal_=0, bytesLive_=0, peakLive_=0;
    std::optional<std::size_t> failAfter_;   // injection de faute : lève std::bad_alloc à la N-ième allocation
    void* do_allocate(std::size_t, std::size_t) override;
    void  do_deallocate(void*, std::size_t, std::size_t) override;
    bool  do_is_equal(const memory_resource&) const noexcept override;
};
```
- Le `failAfter_` sert **à la fois** à l'instrumentation et à l'injection d'exceptions (C6, tests de rollback). C'est une idée simple et élégante.
- Distinguer **3 niveaux** dans le rapport : (a) allocations demandées par le conteneur (ressource instrumentée placée *devant* le pool), (b) allocations amont du pool (instrumentée placée *derrière* le pool), (c) empreinte réelle du processus (`GetProcessMemoryInfo` → `PrivateUsage`, `PeakWorkingSetSize`).
- **Durée de vie (C5)** : dans la classe, la ressource est déclarée **avant** le conteneur. Les membres sont détruits dans l'ordre inverse, donc le conteneur est détruit d'abord.

### 3.6 Arborescence du dépôt
```
sensor-storage/
├── CMakeLists.txt  CMakePresets.json  README.md
├── include/storage/  Sensor.hpp  IStorage.hpp  TreeStorage.hpp  HashStorage.hpp
│                     HybridStorage.hpp  InstrumentedStorage.hpp  StorageFactory.hpp
│                     StorageEngine.hpp  CountingResource.hpp  Errors.hpp  Validator.hpp
├── src/              (implémentations) + main.cpp (console)
├── tests/            test_contract.cpp (paramétré ×3)  test_hybrid_invariants.cpp
│                     test_exceptions.cpp  test_engine.cpp  test_pmr.cpp
├── audit/            c1_erase_iter.cpp … c8_data_race.cpp  (chacun : version BUG + version FIX)
├── examples/         shared_weak_demo.cpp (M03)
├── bench/            bench_main.cpp  datasets.hpp  timer.hpp  → results/raw_*.csv
├── scripts/          plot.py  run_all.ps1  run_sanitizers.sh
└── docs/             uml_class.puml  uml_seq_put.puml  rapport/
```

---

## 4. Instructions de réalisation (par phase)

> Chaque phase se termine par un livrable vérifiable. On peut les donner une par une comme consignes de travail.

### Phase 1 — Conception (semaine 1)
1. Écrire `Sensor`, `Validator`, la hiérarchie d'exceptions et `IStorage`.
2. Diagramme de classes UML (toutes les classes ci-dessus, avec les relations de composition `unique_ptr` et d'association non propriétaire `Sensor*`).
3. Diagramme de séquence de `put` sur `HybridStorage`, **avec le chemin d'exception et le rollback**.
4. Mettre en place le squelette CMake, les presets, GoogleTest et un premier test vide qui passe.
**Livrable :** dossier de conception et dépôt qui compile.

### Phase 2 — Les 3 moteurs (semaine 2)
1. `TreeStorage` : `range` avec `lower_bound(lo)` et `upper_bound(hi)`.
2. `HashStorage` : `range` par scan et filtrage puis `std::sort`. Le parcours ordonné copie les clés et les trie (le coût est **voulu** : il illustre le compromis).
3. `HybridStorage` : index et invariants, plus `validate()` appelée en Debug après chaque mutation (`assert`).
4. `StorageFactory` + `StorageEngine` (Facade), avec F08 (filtrage par type, état, localisation) et F09 (total, actifs/inactifs, moyenne des mesures) implémentés dans la Facade via `forEachOrdered`, donc une seule fois pour les 3 stratégies.
5. Console : menu ajouter / chercher / modifier / supprimer / afficher / intervalle / filtrer / stats / vider / changer de stratégie / lancer un mini-bench.
**Livrable :** prototype fonctionnel + tests du contrat qui passent sur les 3 stratégies.

### Phase 3 — Decorator, pmr, exceptions, audit (semaine 3)
1. `InstrumentedStorage` (compteurs + latence cumulée et max par opération).
2. `CountingResource` et branchement de `std::pmr` dans les 3 stratégies (paramètre `memory_resource*` passé par la Factory).
3. Tests d'injection de fautes avec `failAfter_ = 0..N` : après chaque `bad_alloc`, vérifier `validate() == true` et `size()` inchangé.
4. Les 8 cas d'audit C1–C8 (voir §5.3), chacun dans un exécutable isolé.
5. `examples/shared_weak_demo.cpp` : cycle `shared_ptr`, correction avec `weak_ptr`, `use_count()` affiché (M03, C4).
**Livrable :** version instrumentée, ASan et UBSan au vert.

### Phase 4 — Benchmarks, rapport, soutenance (semaine 4)
1. Lancer la campagne complète (§6), en Release, épinglée sur un P-core.
2. `plot.py` génère tous les graphiques depuis les CSV bruts.
3. Rédiger le rapport (§7), préparer la démo et les réponses aux questions de soutenance (§8).
**Livrable :** version finale, rapport PDF, slides.

---

## 5. Tests et validation

### 5.1 Tests fonctionnels (GoogleTest, **paramétrés sur Tree/Hash/Hybrid**)
| Code | Test | Assertion |
|---|---|---|
| T01 | Insertion + recherche | `get(id)` renvoie un objet égal à celui inséré |
| T02 | Doublon | `add` lève `DuplicateKeyError`, l'état est inchangé ; `put` remplace et renvoie `false` |
| T03 | Modification + suppression | valeurs mises à jour ; après `erase`, `get` renvoie `nullptr` |
| T04 | Clé inexistante | `get` renvoie `nullptr`, `update` lève `KeyNotFoundError`, `erase` renvoie `false` |
| T05 | Intervalle vide / inversé | `range(50,10)` vide ; `range` hors bornes vide ; bornes **inclusives** vérifiées |
| T06 | Filtrage + stats | jeu connu, résultats attendus exacts (moyenne avec tolérance) |
| T07 | Changement de stratégie | Tree→Hash→Hybrid→Tree : même contenu, même ordre, `validate()` |
| T08 | Exceptions | données invalides (NaN, occupancy à 150, nom vide, id ≤ 0) : exception levée, rien n'est inséré |
| T09 | ASan / UBSan / LSan | toute la suite passe sous `-fsanitize=address,undefined` dans WSL2 |
| T10 | Vérif. bench | chaque mesure vérifie un *checksum* (somme des ids trouvés) pour prouver que le travail a été fait et non optimisé |
| +   | Stockage vide | `size()==0`, `range` vide, stats sans division par zéro |
| +   | Invariants hybride | `validate()` après chaque op d'une séquence aléatoire de 10 000 ops (graine fixe), comparée à un `std::map` de référence (**test différentiel**) |
| +   | Injection de fautes | boucle `failAfter = 0…50` sur `put` : invariants OK, taille inchangée |
| +   | Libération (M08) | après `clear()` ou destruction : `CountingResource.bytesLive == 0` |

### 5.2 Sanitizers (dans WSL2)
```bash
cmake --preset asan && cmake --build --preset asan && ctest --preset asan
# preset asan : -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all
```
Conserver la sortie console (capture ou log) comme **preuve** pour le rapport.

### 5.3 Audit mémoire C1–C8 (les 8 cas, 4 au minimum demandés)
Chaque fichier `audit/cX_*.cpp` contient `bug()` (compilée seulement avec `-DAUDIT_BUG`) et `fixed()`. On montre la sortie ASan, TSan ou le crash pour la version bug, et une exécution propre pour la version fix.

| Cas | Bug reproduit | Correction | Outil |
|---|---|---|---|
| C1 | `for (it…) if (cond) m.erase(it);` puis `++it` | `it = m.erase(it);` ou `std::erase_if` | ASan (heap-use-after-free) |
| C2 | itérateur gardé, puis insertions qui déclenchent un rehash | `reserve()` en amont, ou garder la **clé** / un **pointeur vers l'élément** (qui reste valide) | ASan / assert |
| C3 | `const Sensor* p = get(5); erase(5); p->speed` | ne pas garder d'observateur au-delà d'une mutation ; ou renvoyer une copie / un `std::optional<Sensor>` | ASan |
| C4 | `Parent ↔ Child` en `shared_ptr` mutuels | `weak_ptr` côté enfant | LSan (fuite) + `use_count` |
| C5 | ressource pmr déclarée après le conteneur (ou locale détruite trop tôt) | ordre de déclaration des membres | ASan |
| C6 | exception entre l'insertion dans `data_` et dans `order_` | rollback (§3.3), testé via `failAfter_` | test d'invariant |
| C7 | liste chaînée de `unique_ptr` avec 1 000 000 de nœuds : destructeur récursif et dépassement de pile | destructeur itératif (boucle avec `std::move(next)`) | crash contre exécution OK |
| C8 | 2 threads qui font `put` sur le même moteur | `std::shared_mutex` (lecteurs multiples, un seul écrivain) | TSan (Linux/WSL2) |

**Invalidations à documenter** (M04, tableau du rapport) :
- `map` : `insert` n'invalide rien ; `erase` invalide seulement l'élément effacé.
- `unordered_map` : un `rehash` invalide **tous les itérateurs** mais **pas** les pointeurs et références ; `erase` invalide l'élément effacé.
- `vector` (résultats de `range`) : une réallocation invalide tout.
- `clear` et destruction du moteur : tout est invalidé.

---

## 6. Benchmarking (protocole rigoureux)

### 6.1 Règles
- Build **Release** (`/O2` ou `-O2 -DNDEBUG`), **sans sanitizers**, sans `validate()` dans les boucles.
- **Jeux de données générés hors zone chronométrée**, avec `std::mt19937_64` et une **graine fixe** (par exemple 42) écrite dans le CSV.
- Tailles N = **1 000, 10 000, 100 000, 1 000 000** (cela couvre les deux sujets).
- **10 répétitions** par configuration (≥ 7 exigé) + 1 warm-up écarté. On rapporte **médiane, min, max, Q1/Q3 (IQR)** et on exprime le résultat en **ns/opération**.
- Moteur reconstruit à chaque répétition, ordre des stratégies alterné.
- Anti-optimisation : accumuler un checksum dans une variable `volatile` (ou une fonction `doNotOptimize`).
- Épinglage sur un P-core, priorité haute (§2.1).
- **CSV brut** conservé : `experiment,strategy,variant,N,rep,total_ns,ns_per_op,allocs,bytes,checksum`.

### 6.2 Expériences
| Code | Expérience | Variantes | Ce qu'on cherche à montrer |
|---|---|---|---|
| B01 | Insertion | clés **aléatoires, croissantes, décroissantes** | Tree : effet de l'ordre (localité, rééquilibrages) ; Hash : coût des rehash (avec ou sans `reserve`) ; Hybrid : coût des 2 index |
| B02 | Recherche exacte | **succès** et **échec** (clés absentes) | O(1) contre O(log n) ; à 1M, les défauts de cache dominent |
| B03 | Suppression | ordre **aléatoire** et **séquentiel** | idem + coût de libération des nœuds |
| B04 | Parcours complet | ordonné | Hash pénalisé par le tri : O(n log n) |
| B05 | Intervalle | **étroit** (k = 10) et **large** (k = 10 % de N) | Tree/Hybrid en O(log n + k), Hash en O(n) |
| B06 | Decorator | avec / sans `InstrumentedStorage` | surcoût absolu (ns/op) et relatif (%) |
| B07 | Abstraction | appel **virtuel** (`IStorage&`) contre **template** (`Engine<TreeStorage>`) | coût du dispatch dynamique (souvent négligeable devant le pointer-chasing : à vérifier) |
| B08 | Allocateurs | `new_delete_resource` contre `unsynchronized_pool_resource` contre `monotonic_buffer_resource` | temps d'insertion/destruction + nombre d'allocations |
| B09 | Mémoire | allocs, désallocs, octets, **octets/élément**, empreinte du processus | **surcoût du double index** de l'Hybrid |
| B10 | Mixte (optionnel) | 80 % get / 15 % update / 5 % range | scénario réaliste de supervision |

### 6.3 Graphiques à produire (matplotlib, depuis les CSV)
1. **Insertion ns/op en fonction de N** (axe x en log), 3 courbes de stratégie, une par variante d'ordre (3 sous-graphiques).
2. **get succès/échec** : barres groupées par N.
3. **Suppression** aléatoire contre séquentielle.
4. **Intervalle étroit/large** en log-log : la pente montre O(n) contre O(log n + k).
5. **Parcours ordonné** : Hash nettement au-dessus si le tri pèse.
6. **Boxplots** de dispersion (10 répétitions) à N = 1M.
7. **Octets par élément** par stratégie : surcoût de l'hybride.
8. **Allocations** std contre pool contre monotonic (barres + temps).
9. **Surcoût du Decorator** et **virtuel contre template** (barres avec % de surcoût).
10. **Courbe théorique superposée** (n, n·log n, normalisées sur le premier point) pour comparer complexité théorique et mesurée.

**Interprétation attendue** (ce sont des *hypothèses à confirmer ou réfuter*, pas des résultats) : le hachage devrait gagner en recherche exacte, mais l'écart peut se réduire ou varier à 1M à cause des défauts de cache (L3 de 24 Mo sur le 12700H : on peut comparer la taille des données à la taille du L3). Les clés croissantes peuvent favoriser `map` grâce à la localité des allocations. L'hybride paie environ deux fois en écriture mais gagne sur les deux types de lecture. **N'écrire que ce que les mesures montrent.**

---

## 7. Plan du rapport (10 à 15 pages)

**Page de garde** : titre, ERRAMI YOUSSEF (+ binôme), module, date.
1. **Introduction** (½ p) : contexte, problématique, contributions.
2. **Analyse des besoins** (1 p) : F01–F12, contraintes, règles de validation (tableau des plages).
3. **Architecture et conception** (2–3 p) : UML de classes, séquence `put` hybride, tableau des patterns **avec leurs compromis**, complexités théoriques.
4. **Choix des structures de données** (1–1,5 p) : pourquoi `unordered_map` propriétaire et `map<int, Sensor*>` observateur dans l'Hybrid ; alternatives écartées (`unique_ptr` par élément, `vector` trié, `flat_map`) avec leurs raisons.
5. **Gestion mémoire et sûreté** (2 p) : RAII, propriété, politique copie/move, stabilité des adresses, tableau d'invalidations, garantie forte et rollback, cas C1–C8 (code bug/fix + capture ASan).
6. **Allocateurs pmr** (1 p) : CountingResource, les 3 niveaux de mesure, durée de vie.
7. **Tests et validation** (1 p) : matrice T01–T10 (OK/KO), test différentiel, injection de fautes, sorties sanitizers.
8. **Protocole expérimental** (1 p) : **machine (MSI Stealth GS66, i7-12700H 6P+8E, 16 Go DDR5, RTX 3070 Ti non sollicitée)**, OS, compilateur, flags, épinglage sur un P-core, répétitions, graine, statistiques.
9. **Résultats et analyse** (3–4 p) : graphiques 1–10, tableaux de médianes, **écarts entre théorie et mesures** (cache, allocations, rehash, prédiction de branchement).
10. **Limites et pistes** (½ p) : concurrence (`shared_mutex`), `flat_map` C++23, hachage plus rapide (abseil/robin-hood), Observer/Command, persistance.
11. **Conclusion** (½ p) : quelle stratégie pour quel profil de charge (tableau de recommandation).
**Annexes** : README, extraits de CSV bruts, commandes de reproduction.

---

## 8. Préparation de la soutenance (questions du sujet)
- **Pourquoi deux index ?** Pour avoir O(1) en `get` **et** O(log n + k) en `range`. Le surcoût est un nœud de `map` par clé (clé + pointeur + 3 pointeurs d'arbre + couleur + en-tête d'allocation). On montre la valeur mesurée en B09.
- **unique_ptr / shared_ptr / observateur** : propriété exclusive / partagée avec compteur atomique / aucune propriété (le pointeur ne doit pas survivre à l'objet).
- **Rehash** : il réalloue le tableau de buckets (les itérateurs pointent dans cette structure), mais les **nœuds** ne bougent pas, donc les pointeurs vers les éléments restent valides.
- **Garantie forte en insertion hybride** : insertion ordonnée en deux étapes avec rollback, ou préparation de tout ce qui peut lever avant de valider ; testée par `failAfter_`.
- **Quand PMR aide ou nuit** : le pool aide quand il y a beaucoup de petites allocations de même taille (nœuds) ; il nuit si la mémoire n'est jamais rendue (monotonic), en multi-thread (`unsynchronized`) ou pour de très grosses allocations.
- **Algorithme, cache ou pattern ?** B07/B06 isolent le coût des patterns ; la comparaison entre clés croissantes et aléatoires isole la localité ; la variation de N isole la complexité.
- **Concurrence** : `std::shared_mutex`, ne pas renvoyer de pointeur observateur (renvoyer une copie), sinon sharding par plage de clés.

---

## 9. Checklist finale (conditions d'acceptation)
- [ ] 3 stratégies, **même contrat**, tests paramétrés au vert
- [ ] Hybride : invariants OK après opérations normales **et** fautes injectées
- [ ] 0 erreur ASan / UBSan / LSan ; aucun comportement indéfini dans le programme livré (les bugs ne vivent que dans `audit/` sous `-DAUDIT_BUG`)
- [ ] Aucun `new`/`delete` dans la logique métier
- [ ] Benchmarks Release, ≥ 7 répétitions, médiane + dispersion, CSV bruts conservés, **aucune valeur inventée**
- [ ] UML classes + séquence, justification des patterns
- [ ] README : prérequis, build, tests, bench, génération des graphiques
- [ ] Rapport 10–15 p + slides + démo console
