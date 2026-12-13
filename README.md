# Moteur de stockage en mémoire pour capteurs — C++20

**Auteur : ERRAMI YOUSSEF** — Projet C++ avancé, 4ᵉ année Génie Logiciel

Moteur clé-valeur en mémoire qui stocke les dernières mesures de capteurs connectés.
Il propose **trois stratégies de stockage interchangeables** pendant l'exécution, et les
compare avec des benchmarks reproductibles.

| Stratégie | Structure | Point fort |
|---|---|---|
| `TreeStorage` | `std::pmr::map<int, Sensor>` | ordre natif, intervalles en O(log n + k) |
| `HashStorage` | `std::pmr::unordered_map<int, Sensor>` | recherche exacte en O(1) en moyenne |
| `HybridStorage` | `unordered_map` propriétaire + `map<int, Sensor*>` observateur | les deux à la fois, sans dupliquer les données |

Le projet comprend aussi :
- les **patterns** Strategy, Factory, Facade et Decorator (instrumentation) ;
- la gestion mémoire **RAII**, `unique_ptr`, et une **ressource `std::pmr` instrumentée** qui peut aussi injecter des pannes ;
- une **garantie forte face aux exceptions**, avec rollback de l'index hybride en cas d'échec ;
- **139 tests GoogleTest**, un **audit mémoire C1–C8** vérifié sous ASan, UBSan, LSan et TSan ;
- une **campagne de benchmarks B01–B10** avec graphiques.

---

## Sommaire
1. [Démarrage rapide](#1-démarrage-rapide)
2. [Prérequis](#2-prérequis)
3. [Installation sous Windows (MSYS2)](#3-installation-sous-windows-msys2)
4. [Installation sous Linux](#4-installation-sous-linux)
5. [Sans installer de compilateur : Docker](#5-sans-installer-de-compilateur--docker)
6. [Compiler et tester](#6-compiler-et-tester)
7. [Utiliser l'application console](#7-utiliser-lapplication-console)
8. [Lancer les benchmarks](#8-lancer-les-benchmarks)
9. [Sanitizers et audit mémoire](#9-sanitizers-et-audit-mémoire)
10. [Utiliser le moteur dans votre code](#10-utiliser-le-moteur-dans-votre-code)
11. [Structure du dépôt](#11-structure-du-dépôt)
12. [Dépannage](#12-dépannage)

---

## 1. Démarrage rapide

Une fois les prérequis installés (sections 2 à 4) :

```bash
git clone https://github.com/<utilisateur>/<depot>.git
cd <depot>
cmake --preset release
cmake --build --preset release
ctest --preset release                 # 139 tests
./build/release/sensor_console         # application de démonstration
```

> Sous Windows, l'exécutable s'appelle `build\release\sensor_console.exe`.

---

## 2. Prérequis

| Outil | Version minimale | Versions testées | Utilisé pour |
|---|---|---|---|
| Compilateur C++20 | GCC 12 | GCC 16.2 (MSYS2), GCC 15.3 (Linux) | tout le projet |
| CMake | **3.25** (presets v6) | 4.4, 3.31 | build |
| Ninja | 1.10 | 1.13 | générateur utilisé par les presets |
| Git | — | — | cloner le dépôt |
| Connexion Internet | — | — | 1ʳᵉ configuration : CMake télécharge GoogleTest 1.17 |
| Python 3 + matplotlib | 3.9 | 3.14 + matplotlib 3.11 | graphiques (facultatif) |
| Docker | — | 29.x | sanitizers depuis Windows (facultatif) |

Seuls **GCC sous Windows (MSYS2)** et **GCC sous Linux** ont été testés. Clang
et MSVC devraient fonctionner (le code est standard C++20, sans extension), mais
ils n'ont pas été vérifiés.

---

## 3. Installation sous Windows (MSYS2)

**1. Installer MSYS2** depuis <https://www.msys2.org> (chemin par défaut `C:\msys64`).

**2. Ouvrir le terminal « MSYS2 UCRT64 »** et installer la chaîne d'outils :

```bash
pacman -Syu        # mise à jour (fermer puis rouvrir le terminal si demandé)
pacman -S --needed mingw-w64-ucrt-x86_64-gcc \
                   mingw-w64-ucrt-x86_64-cmake \
                   mingw-w64-ucrt-x86_64-ninja \
                   mingw-w64-ucrt-x86_64-python-matplotlib \
                   git
```

**3. Rendre les outils visibles depuis PowerShell.** Deux possibilités :

- pour la session en cours seulement :
  ```powershell
  $env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
  ```
- de façon permanente : *Paramètres → Système → Informations système → Paramètres
  avancés → Variables d'environnement*, puis ajouter `C:\msys64\ucrt64\bin` au
  `Path` de l'utilisateur.

**4. Vérifier :**

```powershell
g++ --version      # doit afficher 12 ou plus
cmake --version    # doit afficher 3.25 ou plus
ninja --version
```

**5. Cloner et compiler :** voir la [section 6](#6-compiler-et-tester).

> **Conseil :** évitez de placer le dépôt dans un dossier synchronisé (OneDrive,
> Dropbox) si la synchronisation verrouille des fichiers pendant la compilation.

---

## 4. Installation sous Linux

### Ubuntu 24.04 / Debian 13 (et plus récents)

```bash
sudo apt update
sudo apt install -y g++ cmake ninja-build git python3-matplotlib
```

### Ubuntu 22.04

Le CMake fourni (3.22) est trop ancien pour les presets. Installez une version
récente avec pip :

```bash
sudo apt install -y g++-12 ninja-build git python3-pip
pip install --user cmake matplotlib
export CXX=g++-12
```

### Vérification

```bash
g++ --version && cmake --version && ninja --version
```

> Sous Linux, l'épinglage du benchmark utilise `sched_setaffinity`. Les
> informations machine se limitent au CPU, au nombre de threads et au noyau
> (le relevé détaillé, avec le modèle, les cœurs P/E et le plan d'alimentation,
> n'existe que sous Windows).

---

## 5. Sans installer de compilateur : Docker

Le dépôt fournit une image Linux (GCC 15, CMake, Ninja) qui suffit pour compiler
et tester :

```bash
docker build -t sensor-sanitizers docker/
docker run --rm -v "$PWD:/src" sensor-sanitizers \
  bash -c "cmake --preset release && cmake --build --preset release && ctest --preset release"
```

> PowerShell : remplacez `"$PWD:/src"` par `"${PWD}:/src"`.

---

## 6. Compiler et tester

Trois configurations sont prédéfinies dans `CMakePresets.json` :

| Preset | Options | Usage |
|---|---|---|
| `debug` | `-g`, assertions, **`SS_PARANOID`** (vérifie les invariants après chaque modification) | développement, tests |
| `release` | `-O2 -DNDEBUG` | console, **benchmarks** |
| `asan` | `-O1 -g -fsanitize=address,undefined` | Linux uniquement (voir section 9) |

```bash
cmake --preset debug       # 1re fois : télécharge GoogleTest
cmake --build --preset debug
ctest --preset debug       # résultat attendu : 100% tests passed out of 139
```

Les exécutables sont produits dans `build/<preset>/` :

| Exécutable | Rôle |
|---|---|
| `sensor_console` | application console de démonstration |
| `storage_tests` | les 139 tests GoogleTest (`ctest` les lance) |
| `storage_bench` | campagne de benchmarks B01–B10 |
| `shared_weak_demo` | démonstration `shared_ptr` / `weak_ptr` |
| `audit_c1_erase_iterator` … `audit_c8_data_race` | cas d'audit mémoire (versions corrigées) |

Pour lancer un seul groupe de tests :

```bash
./build/debug/storage_tests --gtest_filter='*Hybrid*'
```

---

## 7. Utiliser l'application console

```bash
./build/release/sensor_console
```

```
[strategie : tree | 0 capteur(s)]
  1 Ajouter            2 Rechercher         3 Modifier
  4 Supprimer          5 Afficher tout      6 Afficher (ordre id)
  7 Intervalle d'ids   8 Filtrer            9 Statistiques
 10 Reinitialiser     11 Changer strategie 12 Generer N capteurs
 13 Verifier les index (validate)  14 Metriques (Decorator)
  0 Quitter
```

Démonstration conseillée :

1. **12** : générer `10000` capteurs à partir de l'id `1` ;
2. **9** : afficher les statistiques ;
3. **7** : afficher l'intervalle `100` à `110` ;
4. **11** : passer en `hybrid` (migration sans perte, durée affichée) ;
5. **13** : vérifier la cohérence des deux index ;
6. **14** : afficher les métriques collectées par le Decorator.

Règles de validation des capteurs : `id > 0` ; nom et localisation non vides
(64 caractères au plus) ; type parmi `speed`, `flow`, `occupancy`, `mixed` ;
vitesse dans [0, 300] ; débit dans [0, 10000] ; occupation dans [0, 100] ;
aucune valeur NaN ou infinie. Une donnée invalide est refusée **avant** toute
modification du stockage.

---

## 8. Lancer les benchmarks

Les benchmarks doivent être compilés en **Release** : le programme refuse de
s'exécuter en Debug.

**Windows (script tout-en-un : compilation, mesures, graphiques) :**

```powershell
powershell -ExecutionPolicy Bypass -File scripts\run_benchmarks.ps1 --quick   # ~1 min : N = 1k, 10k ; 3 répétitions
powershell -ExecutionPolicy Bypass -File scripts\run_benchmarks.ps1           # complet : ~20–25 min
```

**Linux :**

```bash
cmake --preset release && cmake --build --preset release
./build/release/storage_bench --quick
python3 scripts/plot.py
```

Options de `storage_bench` :

| Option | Effet |
|---|---|
| `--quick` | N = 1 000 et 10 000, 3 répétitions |
| `--sizes=1000,100000` | tailles à mesurer (par défaut 1k, 10k, 100k, 1M) |
| `--reps=7` | nombre de répétitions (10 par défaut ; une répétition d'échauffement s'ajoute toujours) |
| `--only=B01,B05` | n'exécuter que certaines expériences |
| `--seed=42` | graine des jeux de données |
| `--no-pin` | ne pas épingler le thread sur un cœur |

Expériences : **B01** insertion (clés aléatoires, croissantes, décroissantes, avec
`reserve`) · **B02** recherche (succès, échec) · **B03** suppression · **B04**
parcours · **B05** intervalles étroits et larges · **B06** coût du Decorator ·
**B07** appel virtuel contre appel direct · **B08** allocateurs pmr · **B09**
mémoire · **B10** charge mixte.

Chaque campagne crée un dossier `results/bench_AAAAMMJJ_HHMMSS/` :

| Fichier | Contenu |
|---|---|
| `run_info.txt` | machine, OS, compilateur, options, résolution de l'horloge, protocole, durées réelles |
| `raw.csv` | une ligne par mesure, avec son checksum vérifié |
| `summary.csv` | médiane, quartiles, IQR, min, max, moyenne, écart-type, CV |
| `memory.csv` | allocations et octets par élément |
| `timings.csv` | début, fin et durée de chaque expérience |
| `plots/*.png`, `tables.md` | graphiques et tableaux (`scripts/plot.py`) |

**Pour des mesures fiables :** brancher le secteur, choisir le plan d'alimentation
« Performances optimales » et fermer les autres applications. Ces conditions
sont relevées automatiquement dans `run_info.txt`.

---

## 9. Sanitizers et audit mémoire

MinGW (Windows) ne fournit ni AddressSanitizer, ni UndefinedBehaviorSanitizer,
ni LeakSanitizer, ni ThreadSanitizer. Le script les exécute donc dans Docker,
sous Linux.

**Windows** (Docker Desktop démarré) :

```powershell
powershell -ExecutionPolicy Bypass -File scripts\run_sanitizers.ps1
```

**Linux** (GCC installé localement) :

```bash
bash scripts/run_sanitizers.sh     # le script attend le dépôt dans /src ; sinon, adapter la variable SRC
```

Le script :
1. compile tout avec `-fsanitize=address,undefined` ;
2. lance les 139 tests ;
3. exécute chaque cas d'audit en version **corrigée** (qui doit passer sans erreur)
   et en version **boguée** (que l'outil doit détecter).

Le résumé est écrit dans `results/sanitizers/summary.txt` :

| Cas | Bug reproduit | Détecté par |
|---|---|---|
| C1 | itérateur utilisé après `erase` | ASan |
| C2 | itérateur invalidé par un rehash | mode debug de libstdc++ |
| C3 | pointeur observateur pendant | ASan |
| C4 | cycle de `shared_ptr` | LeakSanitizer |
| C5 | ressource pmr détruite avant le conteneur | ASan |
| C6 | exception entre deux index | test d'invariant |
| C7 | destruction récursive profonde | ASan (stack-overflow) |
| C8 | data race | ThreadSanitizer |

Les versions boguées contiennent volontairement un comportement indéfini. Elles
ne sont compilées qu'avec `-DSS_AUDIT_BUGS=ON` et ne font pas partie du
programme livré.

---

## 10. Utiliser le moteur dans votre code

Ajouter le projet comme sous-répertoire CMake, puis lier la bibliothèque
`storage_core` :

```cmake
set(SS_BUILD_TESTS OFF CACHE BOOL "" FORCE)   # inutile de télécharger GoogleTest
add_subdirectory(chemin/vers/le/depot)
target_link_libraries(mon_programme PRIVATE storage_core)
```

```cpp
#include "storage/StorageEngine.hpp"
#include "storage/Errors.hpp"
using namespace storage;

int main() {
    StorageEngine engine(StorageKind::Hybrid, StorageOptions{.instrumented = true});

    engine.add(Sensor{.id = 1, .name = "S-001", .location = "A1-Nord", .type = "speed",
                      .speed = 87.5, .flow = 1200, .occupancy = 35, .value = 87.5,
                      .timestamp = 1700000000000, .active = true});

    if (auto s = engine.find(1)) { /* copie sûre : std::optional<Sensor> */ }

    for (const Sensor& s : engine.range(1, 100)) { /* ids 1..100 inclus, triés */ }

    engine.switchStrategy(StorageKind::Tree);   // migration sans perte (garantie forte)

    try {
        engine.add(*engine.find(1));            // id 1 déjà présent
    } catch (const DuplicateKeyError& e) {
        // le moteur est resté dans son état précédent
    } catch (const StorageError& e) {           // racine commune : InvalidSensorError, KeyNotFoundError…
    }
}
```

La documentation de chaque classe se trouve en commentaire en tête de son
fichier, dans `include/storage/`.

---

## 11. Structure du dépôt

```
├── CMakeLists.txt, CMakePresets.json
├── include/storage/     interfaces et classes publiques
│   ├── Sensor.hpp, Validator.hpp, Errors.hpp
│   ├── IStorage.hpp                  (Strategy)
│   ├── TreeStorage.hpp, HashStorage.hpp, HybridStorage.hpp
│   ├── StorageFactory.hpp            (Factory)
│   ├── StorageEngine.hpp             (Facade)
│   ├── InstrumentedStorage.hpp       (Decorator)
│   └── CountingResource.hpp          (std::pmr instrumenté)
├── src/                 implémentations
├── app/                 application console
├── tests/               tests GoogleTest
├── audit/               cas C1–C8 (BUG avec -DAUDIT_BUG, FIX sinon)
├── examples/            démonstration shared_ptr / weak_ptr
├── bench/               programme de benchmark
├── scripts/             run_benchmarks.ps1, run_sanitizers.ps1/.sh, plot.py
├── docker/              image Linux (sanitizers)
├── docs/                UML PlantUML (classes, séquence put hybride)
└── results/             sorties des benchmarks et des sanitizers
```

Les diagrammes UML (`docs/*.puml`) s'affichent avec l'extension VS Code
*PlantUML* ou sur <https://www.plantuml.com/plantuml>.

---

## 12. Dépannage

| Symptôme | Cause | Solution |
|---|---|---|
| `cmake` ou `g++` « introuvable » dans PowerShell | outils MSYS2 absents du PATH | `$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"` (section 3) |
| `python` ouvre le Microsoft Store | alias Windows prioritaire | utiliser le Python MSYS2 après avoir modifié le PATH, ou désactiver l'alias dans *Paramètres → Applications → Alias d'exécution* |
| `CMake 3.25 or higher is required` | CMake trop ancien | installer une version récente (`pip install cmake` ou MSYS2) |
| Échec du téléchargement de GoogleTest | pas d'accès Internet | relancer `cmake --preset …` une fois connecté ; ou `-DSS_BUILD_TESTS=OFF` |
| `Could not find Ninja` | Ninja absent | installer `ninja` (MSYS2 : `mingw-w64-ucrt-x86_64-ninja`, apt : `ninja-build`) |
| `storage_bench` affiche « Refus : build Debug » | benchmark compilé en Debug | `cmake --preset release && cmake --build --preset release` |
| Un script `.ps1` est bloqué | politique d'exécution | lancer avec `powershell -ExecutionPolicy Bypass -File …` |
| `run_sanitizers.ps1` échoue tout de suite | Docker Desktop arrêté | démarrer Docker Desktop, puis relancer |
| Erreurs de fin de ligne (`\r`) dans `run_sanitizers.sh` | fichier converti en CRLF par Git | `git config core.autocrlf input`, puis cloner à nouveau (`.gitattributes` force LF) |
| `ModuleNotFoundError: matplotlib` | dépendance manquante | MSYS2 : `pacman -S mingw-w64-ucrt-x86_64-python-matplotlib` ; Linux : `pip install matplotlib` |
| Mesures très dispersées | turbo, thermique, plan « Économie d'énergie », autres applications | brancher le secteur, plan « Performances optimales », fermer les autres applications, relancer |
