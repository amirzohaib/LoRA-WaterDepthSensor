$ErrorActionPreference = 'Stop'

$env:TOOL_ROOT_HINTS = @(
    # Legacy portable download location
    (Join-Path $env:LOCALAPPDATA 'Arm'),
    # VS Code extension directory (Keil Studio Pack or similar)
    (Join-Path $env:USERPROFILE '.vscode\extensions')
)

function Resolve-ToolPath {
    param(
        [string]$ToolName,      # e.g. 'ArmCompiler6_6.24.0', 'CMSIS-Toolbox_2.15.0'
        [string]$SubPath        # relative path from the tool root, e.g. 'bin'
    )
    # 1. Check explicit environment variable overrides first
    $envVar = "${ToolName.ToUpper()}_ROOT"
    if ($env:$envVar) {
        $candidate = Join-Path $env:$envVar $SubPath
        if (Test-Path $candidate) { return $candidate }
    }
    # 2. Scan known root hints for a folder that matches the tool name
    foreach ($root in $env:TOOL_ROOT_HINTS) {
        if (-not (Test-Path $root)) { continue }
        $possible = Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
                    Where-Object { $_.Name -like "*${ToolName}*" } |
                    Select-Object -First 1
        if ($possible) {
            $candidate = Join-Path $possible.FullName $SubPath
            if (Test-Path $candidate) { return $candidate }
        }
    }
    return $null
}

$compilerBin = Resolve-ToolPath -ToolName 'ArmCompiler6_6.24.0' -SubPath 'bin'
$toolboxBin = Resolve-ToolPath -ToolName 'CMSIS-Toolbox_2.15.0' -SubPath 'bin'
$cmakeBin   = Resolve-ToolPath -ToolName 'CMake_3.28.4'             -SubPath 'bin'
$ninjaBin   = Resolve-ToolPath -ToolName 'Ninja_1.12.0'             -SubPath ''
$cbuild     = Join-Path $toolboxBin 'cbuild.exe'
$fromelf    = Join-Path $compilerBin 'fromelf.exe'
$requiredPaths = @($compilerBin, $toolboxBin, $cmakeBin, $ninjaBin, $cbuild, $fromelf) | Where-Object { $_ }

foreach ($path in $requiredPaths) {
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Required portable tool not found: $path"
    }
}

$stageRoot = Join-Path $env:TEMP ('WaterDepth' + [guid]::NewGuid().ToString('N'))
if ($stageRoot -match '[ &]') {
    throw "The TEMP path must not contain spaces or '&' for the Arm linker: $env:TEMP"
}

$sourceRoot = Split-Path -Parent $PSScriptRoot
$stagedSource = Join-Path $stageRoot 'src'
$buildOutput = Join-Path $stageRoot 'build'
$hexOutput = Join-Path $stageRoot 'hex'
$csolution = Join-Path $stagedSource 'Project\WaterDepth.csolution.yml'
$publishRoot = Join-Path $PSScriptRoot 'PortableBuild'

New-Item -ItemType Directory -Path $stageRoot | Out-Null
Copy-Item -LiteralPath $sourceRoot -Destination $stagedSource -Recurse

$env:AC6_TOOLCHAIN_6_24_0 = $compilerBin
$env:PATH = "$compilerBin;$toolboxBin;$cmakeBin;$ninjaBin;$env:PATH"

& $cbuild $csolution --toolchain AC6 --packs --update-rte --jobs 1 --output $buildOutput
if ($LASTEXITCODE -ne 0) {
    throw "CMSIS build failed with exit code $LASTEXITCODE. Staged sources retained at: $stageRoot"
}

foreach ($role in @('Master', 'Slave')) {
    $axf = Join-Path $buildOutput "out\WaterDepth\$role\WaterDepth.axf"
    $hex = Join-Path $hexOutput "$role\WaterDepth.hex"
    if (-not (Test-Path -LiteralPath $axf)) {
        throw "Expected $role AXF was not produced: $axf. Staged sources retained at: $stageRoot"
    }

    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $hex) | Out-Null
    & $fromelf --i32 --output $hex $axf
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to create $role Intel HEX. Staged sources retained at: $stageRoot"
    }
}

foreach ($role in @('Master', 'Slave')) {
    $destination = Join-Path $publishRoot $role
    New-Item -ItemType Directory -Force -Path $destination | Out-Null
    Copy-Item -LiteralPath (Join-Path $hexOutput "$role\WaterDepth.hex") `
        -Destination (Join-Path $destination 'WaterDepth.hex') -Force
    Write-Output "$role HEX: $(Join-Path $destination 'WaterDepth.hex')"
}

Remove-Item -LiteralPath $stageRoot -Recurse -Force
