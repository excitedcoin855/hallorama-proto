$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$UE = "C:\Program Files\Epic Games\UE_5.8"
$UBT = "$UE\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe"
$UECmd = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$UProject = "$RepoRoot\game\HalloramaProto.uproject"
$PyVenv = "$RepoRoot\.venv\Scripts\python.exe"

Write-Host "=== 1. Compile HalloramaProtoEditor (Editor Target) ==="
& $UBT HalloramaProtoEditor Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "HalloramaProtoEditor compile failed" }

Write-Host "=== 2. Compile HalloramaProto (Game Target) ==="
& $UBT HalloramaProto Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "HalloramaProto Game target compile failed" }

Write-Host "=== 3. Run Hallorama.Phase1–Phase8 Automation Tests ==="
& $UECmd "$UProject" -ExecCmds="Automation RunTests Hallorama.Phase1+Hallorama.Phase2+Hallorama.Phase3+Hallorama.Phase4+Hallorama.Phase5+Hallorama.Phase6+Hallorama.Phase7+Hallorama.Phase8;Quit" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -TestExit="Automation Test Queue Empty" -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "Automation tests failed" }

Write-Host "=== 4. Validate & Chaos Bot (demo data/ + games/quinoxica/data/) ==="
& $PyVenv -m tools.validators.validate data
if ($LASTEXITCODE -ne 0) { throw "validate data failed" }
& $PyVenv -m tools.validators.chaos_bot --data data --runs 2000 --seed 42 --mode dev --max-elapsed-sec 10.0
if ($LASTEXITCODE -ne 0) { throw "chaos_bot demo dev failed" }
& $PyVenv -m tools.validators.chaos_bot --data data --runs 2000 --seed 42 --mode release --max-elapsed-sec 10.0
if ($LASTEXITCODE -ne 0) { throw "chaos_bot demo release failed" }

& $PyVenv -m tools.validators.validate games/quinoxica/data
if ($LASTEXITCODE -ne 0) { throw "validate quinoxica failed" }
& $PyVenv -m tools.validators.chaos_bot --data games/quinoxica/data --runs 2000 --seed 42 --mode dev --max-elapsed-sec 10.0
if ($LASTEXITCODE -ne 0) { throw "chaos_bot quinoxica dev failed" }
& $PyVenv -m tools.validators.chaos_bot --data games/quinoxica/data --runs 2000 --seed 42 --mode release --max-elapsed-sec 10.0
if ($LASTEXITCODE -ne 0) { throw "chaos_bot quinoxica release failed" }

Write-Host "=== 5. Dual-Mode Pytest (CI-Safe Unset + UE Required) ==="
Remove-Item Env:HALLORAMA_REQUIRE_UE_OUTPUTS -ErrorAction SilentlyContinue
$sw1 = [System.Diagnostics.Stopwatch]::StartNew()
& $PyVenv -m pytest tools/validators -v
if ($LASTEXITCODE -ne 0) { throw "pytest (CI-safe) failed" }
$sw1.Stop()
Write-Host ("pytest (unset) elapsed: {0:F2}s" -f $sw1.Elapsed.TotalSeconds)

$env:HALLORAMA_REQUIRE_UE_OUTPUTS = "1"
$sw2 = [System.Diagnostics.Stopwatch]::StartNew()
& $PyVenv -m pytest tools/validators -v
if ($LASTEXITCODE -ne 0) { throw "pytest (UE required) failed" }
$sw2.Stop()
Write-Host ("pytest (HALLORAMA_REQUIRE_UE_OUTPUTS=1) elapsed: {0:F2}s" -f $sw2.Elapsed.TotalSeconds)
Remove-Item Env:HALLORAMA_REQUIRE_UE_OUTPUTS -ErrorAction SilentlyContinue

Write-Host "=== PHASE 8 VERIFY COMPLETE ==="
