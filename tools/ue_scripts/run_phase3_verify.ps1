$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$UE = "C:\Program Files\Epic Games\UE_5.8"
$UBT = "$UE\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe"
$UECmd = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$UProject = "$RepoRoot\game\HalloramaProto.uproject"
$PyVenv = "$RepoRoot\.venv\Scripts\python.exe"

Write-Host "=== 1. Generate & Ingest Phase 3 Assets ==="
& $PyVenv -m tools.generators.generate_test_inbox_assets
if ($LASTEXITCODE -ne 0) { throw "generator failed" }
& $PyVenv -m tools.ingest phase3-batch
if ($LASTEXITCODE -ne 0) { throw "phase3-batch ingest failed" }

Write-Host "=== 2. Compile HalloramaProtoEditor ==="
& $UBT HalloramaProtoEditor Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "UBT compile failed" }

Write-Host "=== 3. Sync All 7 Entities ==="
& $UECmd "$UProject" -run=pythonscript -script="$RepoRoot\tools\ue_scripts\sync_entities.py" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash
if ($LASTEXITCODE -ne 0) { throw "sync_entities.py failed" }

Write-Host "=== 4. Build OFPA District Maps ==="
Remove-Item "$RepoRoot\game\Content\Maps\L_D01_Foundry.umap","$RepoRoot\game\Content\Maps\L_D12_Spire.umap" -Force -ErrorAction SilentlyContinue
Remove-Item "$RepoRoot\game\Content\__ExternalActors__\Maps\L_D01_Foundry","$RepoRoot\game\Content\__ExternalActors__\Maps\L_D12_Spire" -Recurse -Force -ErrorAction SilentlyContinue
& $UECmd "$UProject" -run=pythonscript -script="$RepoRoot\tools\ue_scripts\build_district_maps.py" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash
if ($LASTEXITCODE -ne 0) { throw "build_district_maps.py failed" }

Write-Host "=== 5. Run Hallorama.Phase1+Phase2+Phase3 Automation Tests ==="
& $UECmd "$UProject" -ExecCmds="Automation RunTests Hallorama.Phase1+Hallorama.Phase2+Hallorama.Phase3;Quit" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -TestExit="Automation Test Queue Empty" -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "Automation tests failed" }

Write-Host "=== 6. Validate Data, Chaos Bot & Pytest ==="
& $PyVenv -m tools.validators.validate data
if ($LASTEXITCODE -ne 0) { throw "validate data failed" }
& $PyVenv -m tools.validators.chaos_bot --data data --runs 1000 --seed 42
if ($LASTEXITCODE -ne 0) { throw "chaos_bot failed" }

$env:HALLORAMA_REQUIRE_UE_OUTPUTS = "1"
& $PyVenv -m pytest tools/validators -v
if ($LASTEXITCODE -ne 0) { throw "pytest failed" }
Remove-Item Env:HALLORAMA_REQUIRE_UE_OUTPUTS -ErrorAction SilentlyContinue

Write-Host "=== PHASE 3 VERIFY COMPLETE ==="
