$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$UE = "C:\Program Files\Epic Games\UE_5.8"
$UBT = "$UE\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe"
$UECmd = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$UProject = "$RepoRoot\game\HalloramaProto.uproject"
$PyVenv = "$RepoRoot\.venv\Scripts\python.exe"

Write-Host "=== 1. Generate raw test assets in inbox/ ==="
& $PyVenv -m tools.generators.generate_test_inbox_assets
if ($LASTEXITCODE -ne 0) { throw "generate_test_inbox_assets failed" }

Write-Host "=== 2. Ingest inbox/ -> assets/ + data/entities/ ==="
& $PyVenv -m tools.ingest phase2-batch
if ($LASTEXITCODE -ne 0) { throw "ingest failed" }

Write-Host "=== 3. Compile HalloramaProtoEditor (incl. HalloramaProtoEditor module) ==="
& $UBT HalloramaProtoEditor Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "UBT compile failed" }

Write-Host "=== 4. Sync Entities into /Game/Entities/ ==="
& $UECmd "$UProject" -run=pythonscript -script="$RepoRoot\tools\ue_scripts\sync_entities.py" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash
if ($LASTEXITCODE -ne 0) { throw "sync_entities.py failed" }

Write-Host "=== 5. Build OFPA Sandbox Map ==="
Remove-Item "$RepoRoot\game\Content\Maps\L_Phase1_Sandbox.umap" -Force -ErrorAction SilentlyContinue
Remove-Item "$RepoRoot\game\Content\__ExternalActors__\Maps\L_Phase1_Sandbox" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item "$RepoRoot\game\Content\__ExternalObjects__\Maps\L_Phase1_Sandbox" -Recurse -Force -ErrorAction SilentlyContinue
& $UECmd "$UProject" -run=pythonscript -script="$RepoRoot\tools\ue_scripts\build_sandbox_map.py" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash
if ($LASTEXITCODE -ne 0) { throw "build_sandbox_map.py failed" }

Write-Host "=== 6. Run Hallorama.Phase1 + Hallorama.Phase2 Automation Tests ==="
& $UECmd "$UProject" -ExecCmds="Automation RunTests Hallorama.Phase1+Hallorama.Phase2;Quit" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -TestExit="Automation Test Queue Empty" -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "Automation tests failed" }

Write-Host "=== 7. Validate data & pytest (HALLORAMA_REQUIRE_UE_OUTPUTS=1) ==="
& $PyVenv -m tools.validators.validate data
if ($LASTEXITCODE -ne 0) { throw "validate data failed" }

$env:HALLORAMA_REQUIRE_UE_OUTPUTS = "1"
& $PyVenv -m pytest tools/validators -v
if ($LASTEXITCODE -ne 0) { throw "pytest failed" }
Remove-Item Env:HALLORAMA_REQUIRE_UE_OUTPUTS -ErrorAction SilentlyContinue

Write-Host "=== PHASE 2 VERIFY COMPLETE ==="
