$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$UE = "C:\Program Files\Epic Games\UE_5.8"
$UBT = "$UE\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe"
$UECmd = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$UProject = "$RepoRoot\game\HalloramaProto.uproject"
$PyVenv = "$RepoRoot\.venv\Scripts\python.exe"
$AudioScript = "$RepoRoot\tools\ue_scripts\sync_audio.py".Replace('\', '/')
$MapScript = "$RepoRoot\tools\ue_scripts\build_district_maps.py".Replace('\', '/')

Write-Host "=== 1. Compile HalloramaProtoEditor (Editor Target) ==="
& $UBT HalloramaProtoEditor Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "HalloramaProtoEditor compile failed" }

Write-Host "=== 2. Compile HalloramaProto (Game Target) ==="
& $UBT HalloramaProto Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "HalloramaProto Game target compile failed" }

Write-Host "=== 3. Sync Audio Assets (assets/audio -> /Game/Audio) ==="
& $UECmd "$UProject" -ExecutePythonScript="$AudioScript" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "sync_audio.py failed" }

Write-Host "=== 4. Rebuild D01 & D12 Playable Vertical Slice Maps ==="
& $UECmd "$UProject" -ExecutePythonScript="$MapScript --districts D01 D12 --force-overwrite" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "build_district_maps.py D01 D12 failed" }

Write-Host "=== 5. Refresh All-12 District Report (Non-Destructive) ==="
& $UECmd "$UProject" -ExecutePythonScript="$MapScript --all" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "build_district_maps.py --all failed" }

Write-Host "=== 6. Run Hallorama.Phase1–Phase6 Automation Tests ==="
& $UECmd "$UProject" -ExecCmds="Automation RunTests Hallorama.Phase1+Hallorama.Phase2+Hallorama.Phase3+Hallorama.Phase4+Hallorama.Phase5+Hallorama.Phase6;Quit" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -TestExit="Automation Test Queue Empty" -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "Automation tests failed" }

Write-Host "=== 7. Validate Data & Chaos Bot (2,000 Runs, dev + release) ==="
& $PyVenv -m tools.validators.validate data
if ($LASTEXITCODE -ne 0) { throw "validate data failed" }
& $PyVenv -m tools.validators.chaos_bot --data data --runs 2000 --seed 42 --mode dev --max-elapsed-sec 10.0
if ($LASTEXITCODE -ne 0) { throw "chaos_bot dev failed" }
& $PyVenv -m tools.validators.chaos_bot --data data --runs 2000 --seed 42 --mode release --max-elapsed-sec 10.0
if ($LASTEXITCODE -ne 0) { throw "chaos_bot release failed" }

Write-Host "=== 8. Dual-Mode Pytest (CI-Safe Unset + UE Required) ==="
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

Write-Host "=== PHASE 6 VERIFY COMPLETE ==="
