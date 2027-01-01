$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$UE = "C:\Program Files\Epic Games\UE_5.8"
$UBT = "$UE\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe"
$UECmd = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$UProject = "$RepoRoot\game\HalloramaProto.uproject"
$PyVenv = "$RepoRoot\.venv\Scripts\python.exe"

Write-Host "=== 1. UBT Compile ==="
& $UBT HalloramaProtoEditor Win64 Development -Project="$UProject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw "UBT compile failed ($LASTEXITCODE)" }

Write-Host "=== 2. Build Master Material ==="
& $UECmd "$UProject" -run=pythonscript -script="$RepoRoot\tools\ue_scripts\build_master_material.py" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash
if ($LASTEXITCODE -ne 0) { throw "build_master_material.py failed ($LASTEXITCODE)" }

Write-Host "=== 3. Build Sandbox Map (OFPA) ==="
& $UECmd "$UProject" -run=pythonscript -script="$RepoRoot\tools\ue_scripts\build_sandbox_map.py" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash
if ($LASTEXITCODE -ne 0) { throw "build_sandbox_map.py failed ($LASTEXITCODE)" }

Write-Host "=== 4. Run Hallorama.Phase1 Automation Tests ==="
& $UECmd "$UProject" -ExecCmds="Automation RunTests Hallorama.Phase1;Quit" -DisablePlugins=ModelContextProtocol -NullRHI -unattended -nop4 -nosplash -TestExit="Automation Test Queue Empty" -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0) { throw "Automation tests failed ($LASTEXITCODE)" }

Write-Host "=== 5. Run Data & Runtime Output Validators ==="
& $PyVenv -m tools.validators.validate data
if ($LASTEXITCODE -ne 0) { throw "validate data failed ($LASTEXITCODE)" }

$env:HALLORAMA_REQUIRE_UE_OUTPUTS = "1"
& $PyVenv -m pytest tools/validators -v
if ($LASTEXITCODE -ne 0) { throw "pytest failed ($LASTEXITCODE)" }
Remove-Item Env:HALLORAMA_REQUIRE_UE_OUTPUTS -ErrorAction SilentlyContinue

Write-Host "=== PHASE 1 BUILD & VERIFY COMPLETE ==="
