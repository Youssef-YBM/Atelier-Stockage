# Moteur de stockage en mémoire pour capteurs (C++20)

Moteur clé-valeur en mémoire, avec trois stratégies interchangeables :
`std::map`, `std::unordered_map`, et une version hybride à deux index.
On peut les échanger pendant l'exécution, les instrumenter, les tester et
mesurer leurs performances.

## Prérequis

| Outil | Version utilisée | Rôle |
|---|---|---|
| GCC (MSYS2 UCRT64) | 16.2 | compilation Windows (tests, console, benchmarks) |
| CMake + Ninja (MSYS2) | 4.4 / 1.13 | build (`CMakePresets.json`) |
| Docker Desktop | 29.x | sanitizers ASan/UBSan/LSan/TSan sous Linux (GCC 15) |
| Python 3 + matplotlib (MSYS2) | 3.14 | graphiques (`scripts/plot.py`) |

GoogleTest 1.17 est téléchargé automatiquement par CMake (`FetchContent`).

Dans PowerShell, ajouter d'abord les outils MSYS2 au PATH :
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
```
Pour installer matplotlib (une seule fois, dans un terminal MSYS2 UCRT64) :
```bash
pacman -S mingw-w64-ucrt-x86_64-python-matplotlib
```

## Compiler et tester

```powershell
cmake --preset debug   ; cmake --build --preset debug   ; ctest --preset debug     # SS_PARANOID : validate() après chaque mutation
cmake --preset release ; cmake --build --preset release ; ctest --preset release
```

## Exécutables (dans `build/<preset>/`)

| Exécutable | Rôle |
|---|---|
| `sensor_console` | application console de démonstration (F01–F11 et métriques du Decorator) |
| `storage_tests` | 139 tests GoogleTest (T01–T10, contrat sur les 3 stratégies, injection de fautes, pmr) |
| `storage_bench` | campagne de benchmarks B01–B10 |
| `shared_weak_demo` | M03 : `shared_ptr` / `weak_ptr` |
| `audit_c1_…` à `audit_c8_…` | cas d'audit mémoire, version corrigée |

## Sanitizers (T09) et audit C1–C8

```powershell
powershell -ExecutionPolicy Bypass -File scripts\run_sanitizers.ps1
```
Le script compile tout dans Docker avec `-fsanitize=address,undefined`. Il
lance ensuite toute la suite de tests, puis chaque cas d'audit en version
corrigée (qui doit passer sans erreur) et en version boguée (que le sanitizer
doit détecter). C8 est vérifié avec ThreadSanitizer. Les journaux complets sont
écrits dans `results/sanitizers/`, avec un résumé dans `summary.txt`.

## Benchmarks

```powershell
powershell -ExecutionPolicy Bypass -File scripts\run_benchmarks.ps1            # complet : N = 1k, 10k, 100k, 1M ; 10 répétitions
powershell -ExecutionPolicy Bypass -File scripts\run_benchmarks.ps1 --quick    # vérification : 1k, 10k ; 3 répétitions
```
Options transmises à `storage_bench` : `--sizes=1000,100000`, `--reps=7`,
`--only=B01,B05`, `--seed=42`, `--no-pin`.

Chaque campagne crée un dossier `results/bench_AAAAMMJJ_HHMMSS/` contenant :

| Fichier | Contenu |
|---|---|
| `run_info.txt` | machine (lue sur le système), OS, compilateur, options, résolution de l'horloge, protocole, début, fin, **durée totale et durée par expérience** |
| `raw.csv` | une ligne par mesure, avec son checksum vérifié (T10) |
| `summary.csv` | médiane, Q1, Q3, IQR, min, max, moyenne, écart-type et CV par configuration |
| `memory.csv` | B09 : allocations et octets par élément, aux niveaux (a) conteneur, (b) amont du pool, (c) processus |
| `timings.csv` | heure de début, heure de fin et durée de chaque expérience, pour chaque N |
| `plots/*.png`, `tables.md` | graphiques et tableaux produits par `scripts/plot.py` à partir des CSV |

Protocole : build Release `-O2`, sans sanitizers. Les données sont générées
hors des zones chronométrées, avec une graine fixe. Une répétition
d'échauffement n'est pas enregistrée. L'ordre des stratégies tourne d'une
répétition à l'autre. Le thread est épinglé sur un P-core, en priorité haute.

## Arborescence

```
include/storage/   interfaces et classes (Sensor, IStorage, Tree/Hash/Hybrid, Factory, Engine, Decorator, CountingResource)
src/               implémentations
app/               console
tests/             GoogleTest
audit/             C1–C8 (BUG avec -DAUDIT_BUG, FIX sinon)
examples/          M03 shared_ptr / weak_ptr
bench/             programme de benchmark
scripts/           sanitizers (Docker), campagne de benchmarks, graphiques
docker/            image Linux pour les sanitizers
docs/              UML PlantUML (classes, séquence put hybride)
results/           sorties brutes (sanitizers, benchmarks)
```
