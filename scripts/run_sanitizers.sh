#!/usr/bin/env bash
# =============================================================================
#  run_sanitizers.sh — exécuté DANS le conteneur Docker (voir run_sanitizers.ps1)
#
#  1. Construit tout le projet avec -fsanitize=address,undefined (+ LSan)
#     et SS_PARANOID (validate() après chaque mutation).
#  2. T09 : lance toute la suite de tests sous ASan/UBSan/LSan.
#  3. Audit : lance chaque cas C1–C8, version FIX (doit être propre) puis
#     version BUG (le sanitizer doit la détecter).
#  4. C8 : build séparé avec ThreadSanitizer (incompatible avec ASan).
#  Toutes les sorties brutes vont dans results/sanitizers/ (preuves pour le rapport).
# =============================================================================
set -u
SRC=/src
OUT=$SRC/results/sanitizers
BUILD=/tmp/build-asan          # dans le conteneur : on n'écrit pas dans OneDrive
mkdir -p "$OUT"
rm -f "$OUT"/*.log "$OUT"/summary.txt

export ASAN_OPTIONS="detect_leaks=1:abort_on_error=0:detect_stack_use_after_return=1"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"

{
  echo "Date      : $(date -u '+%Y-%m-%d %H:%M:%S UTC')"
  echo "Compilo   : $(g++ --version | head -n1)"
  echo "Noyau     : $(uname -sr)"
  echo
} > "$OUT/summary.txt"

echo "=== Configuration + build (ASan + UBSan, SS_PARANOID, SS_AUDIT_BUGS) ==="
cmake -S "$SRC" -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O1 -g" \
  -DSS_SANITIZE=ON -DSS_PARANOID=ON -DSS_AUDIT_BUGS=ON > "$OUT/build.log" 2>&1 \
  && cmake --build "$BUILD" >> "$OUT/build.log" 2>&1
if [ $? -ne 0 ]; then echo "ECHEC du build, voir build.log"; tail -n 30 "$OUT/build.log"; exit 1; fi

echo "=== T09 : suite de tests sous ASan + UBSan + LSan ==="
ctest --test-dir "$BUILD" --output-on-failure > "$OUT/T09_tests_asan_ubsan.log" 2>&1
T09=$?
grep -E "tests passed|tests failed" "$OUT/T09_tests_asan_ubsan.log"
printf "T09  suite complete ASan+UBSan+LSan : exit=%d  %s\n" $T09 \
  "$(grep -E 'tests passed|tests failed' "$OUT/T09_tests_asan_ubsan.log")" >> "$OUT/summary.txt"
echo >> "$OUT/summary.txt"

# Première ligne de diagnostic d'un outil (ASan, UBSan, LSan, TSan, debug libstdc++).
detect() {
  grep -m1 -E "ERROR: AddressSanitizer|runtime error|LeakSanitizer|WARNING: ThreadSanitizer|Error: attempt|INVARIANT VIOLE|Segmentation|stack-overflow" "$1" \
    | sed 's/^[= 0-9]*//' | cut -c1-110
}

run_case() {   # $1 = nom du cas, $2 = exécutable, $3 = suffixe (fix|bug)
  local log="$OUT/$1_$3.log"
  # $2 non quoté exprès : il peut contenir une commande avec arguments (setarch ...)
  timeout 120 $2 > "$log" 2>&1
  local code=$?
  local diag; diag=$(detect "$log")
  printf "%-26s %-3s exit=%-4d %s\n" "$1" "$3" "$code" "${diag:-(aucun diagnostic)}" | tee -a "$OUT/summary.txt"
}

echo "=== Audit C1–C8 (ASan/UBSan/LSan) ==="
for c in c1_erase_iterator c2_rehash_iterator c3_dangling_observer c4_shared_cycle \
         c5_pmr_lifetime c6_two_index_exception c7_recursive_destruction; do
  run_case "$c" "$BUILD/audit_$c"     fix
  run_case "$c" "$BUILD/audit_${c}_bug" bug
done

echo "=== C8 : ThreadSanitizer (build separe) ==="
LIB_SRC=$(ls $SRC/src/*.cpp)
for v in fix bug; do
  DEF=""; [ "$v" = bug ] && DEF="-DAUDIT_BUG"
  g++ -std=c++20 -O1 -g -fsanitize=thread $DEF -I"$SRC/include" \
      "$SRC/audit/c8_data_race.cpp" $LIB_SRC -o /tmp/c8_tsan_$v -pthread >> "$OUT/build.log" 2>&1
  # setarch -R : désactive l'ASLR (TSan refuse certains placements mémoire aléatoires)
  run_case c8_data_race_tsan "setarch $(uname -m) -R /tmp/c8_tsan_$v" "$v"
done

echo
echo "Resume : $OUT/summary.txt"
cat "$OUT/summary.txt"
