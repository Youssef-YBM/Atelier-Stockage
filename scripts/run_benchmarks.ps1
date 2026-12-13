# =============================================================================
#  run_benchmarks.ps1 — Build Release + campagne de benchmarks + graphiques
#  Usage :
#    powershell -ExecutionPolicy Bypass -File scripts\run_benchmarks.ps1            # campagne complète
#    powershell -ExecutionPolicy Bypass -File scripts\run_benchmarks.ps1 --quick    # vérification rapide
#  Les arguments sont transmis à storage_bench (--sizes=, --reps=, --only=, --seed=, --no-pin).
#
#  Avant une campagne officielle : secteur branché, plan « Performances
#  optimales », profil MSI Center « Extreme Performance », autres applications
#  fermées. Ces conditions sont relevées automatiquement dans run_info.txt.
# =============================================================================
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"

Write-Host "== Build Release ==" -ForegroundColor Cyan
cmake --preset release | Out-Null
cmake --build --preset release
if ($LASTEXITCODE -ne 0) { throw "build Release en echec" }

Write-Host "== Campagne de benchmarks ==" -ForegroundColor Cyan
& "$root\build\release\storage_bench.exe" @args
$benchExit = $LASTEXITCODE

Write-Host "== Graphiques ==" -ForegroundColor Cyan
& python "$root\scripts\plot.py"

if ($benchExit -ne 0) { Write-Host "ATTENTION : checksum(s) faux, voir run_info.txt" -ForegroundColor Red }
exit $benchExit
