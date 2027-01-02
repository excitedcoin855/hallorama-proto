$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$UE = "C:\Program Files\Epic Games\UE_5.8"
$UBT = "$UE\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe"
$UECmd = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$UProject = "$RepoRoot\game\HalloramaProto.uproject"
$PyVenv = "$RepoRoot\.venv\Scripts\python.exe"
$MapScript = "$RepoRoot\tools\ue_scripts\build_district_maps.py".Replace('\', '/')

Write-Host "=== 1. Compile HalloramaProtoEditor (Editor) ==="
& $UBT HalloramaProtoEditor Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "HalloramaProtoEditor compile failed" }

Write-Host "=== 2. Compile HalloramaProto (Game Target) ==="
& $UBT HalloramaProto Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "HalloramaProto Game target compile failed" }

Write-Host "=== 3. Build/Verify All 12 OFPA District Maps (LFS-Lock-Safe) ==="
& $UECmd "$UProject" -ExecutePythonScript="$MapScript --all" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "build_district_maps.py failed" }

Write-Host "=== 4. Run Hallorama.Phase1–Phase5 Automation Tests ==="
& $UECmd "$UProject" -ExecCmds="Automation RunTests Hallorama.Phase1+Hallorama.Phase2+Hallorama.Phase3+Hallorama.Phase4+Hallorama.Phase5;Quit" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -TestExit="Automation Test Queue Empty" -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "Automation tests failed" }

Write-Host "=== 5. Validate Data, Chaos Bot (2,000 Runs) & Pytest ==="
& $PyVenv -m tools.validators.validate data
if ($LASTEXITCODE -ne 0) { throw "validate data failed" }
& $PyVenv -m tools.validators.chaos_bot --data data --runs 2000 --seed 42 --max-elapsed-sec 10.0
if ($LASTEXITCODE -ne 0) { throw "chaos_bot failed" }

$env:HALLORAMA_REQUIRE_UE_OUTPUTS = "1"
& $PyVenv -m pytest tools/validators -v
if ($LASTEXITCODE -ne 0) { throw "pytest failed" }
Remove-Item Env:HALLORAMA_REQUIRE_UE_OUTPUTS -ErrorAction SilentlyContinue

Write-Host "=== PHASE 5 VERIFY COMPLETE ==="
