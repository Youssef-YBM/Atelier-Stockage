# =============================================================================
#  run_sanitizers.ps1 — Lance ASan/UBSan/LSan/TSan dans Docker depuis Windows
#  Prérequis : Docker Desktop démarré.
#  Usage     : powershell -ExecutionPolicy Bypass -File scripts\run_sanitizers.ps1
#  Résultats : results\sanitizers\*.log et summary.txt
# =============================================================================
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent

Write-Host "== Construction de l'image (la premiere fois seulement) =="
docker build -t sensor-sanitizers "$root\docker"
if ($LASTEXITCODE -ne 0) { throw "docker build a echoue" }

Write-Host "== Execution des sanitizers =="
# SYS_PTRACE + seccomp=unconfined : nécessaires à LeakSanitizer (arrêt des
# threads) et à setarch -R pour ThreadSanitizer.
docker run --rm --cap-add SYS_PTRACE --security-opt seccomp=unconfined `
    -v "${root}:/src" sensor-sanitizers bash /src/scripts/run_sanitizers.sh
