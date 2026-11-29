$ErrorActionPreference = 'Stop'

$env:TOOL_ROOT_HINTS = @(
    (Join-Path $env:LOCALAPPDATA 'Arm'),
    (Join-Path $env:USERPROFILE '.vscode\extensions')
)

function Resolve-ToolPath {
    param(
        [string]$ToolName,
        [string]$SubPath
    )
    $envVar = "${ToolName.ToUpper()}_ROOT"
    if ($env:$envVar) {
        $candidate = Join-Path $env:$envVar $SubPath
        if (Test-Path $candidate) { return $candidate }
    }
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
$requiredPaths = @($compilerBin, $toolboxBin, $cmakeBin, $ninjaBin, $cbuild, $fromelf)

foreach ($path in $requiredPaths) {
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Required portable tool not found: $path"
    }
}

$stageRoot = Join-Path $env:TEMP ('LR30FlashTest' + [guid]::NewGuid().ToString('N'))
if ($stageRoot -match '[ &]') {
    throw "The TEMP path must not contain spaces or '&' for the Arm linker: $env:TEMP"
}

$sourceRoot = Split-Path -Parent $PSScriptRoot
$stagedSource = Join-Path $stageRoot 'src'
$buildOutput = Join-Path $stageRoot 'build'
$hexOutput = Join-Path $stageRoot 'WaterDepth_FlashTest.hex'
$csolution = Join-Path $stagedSource 'Project\WaterDepth.csolution.yml'
$stagedMain = Join-Path $stagedSource 'Main\main.c'
$testMain = Join-Path $PSScriptRoot 'flash_test_main.c'
$destinationDirectory = Join-Path $PSScriptRoot 'FlashTestBuild'
$destination = Join-Path $destinationDirectory 'LR30_FlashTest.hex'

New-Item -ItemType Directory -Path $stageRoot | Out-Null
Copy-Item -LiteralPath $sourceRoot -Destination $stagedSource -Recurse
Copy-Item -LiteralPath $testMain -Destination $stagedMain -Force

$env:AC6_TOOLCHAIN_6_24_0 = $compilerBin
$env:PATH = "$compilerBin;$toolboxBin;$cmakeBin;$ninjaBin;$env:PATH"

& $cbuild $csolution --toolchain AC6 --packs --update-rte --jobs 1 --output $buildOutput
if ($LASTEXITCODE -ne 0) {
    throw "Flash-test firmware build failed with exit code $LASTEXITCODE. Staged sources retained at: $stageRoot"
}

$axf = Join-Path $buildOutput 'out\WaterDepth\Slave\WaterDepth.axf'
if (-not (Test-Path -LiteralPath $axf)) {
    throw "Expected Slave AXF was not produced: $axf. Staged sources retained at: $stageRoot"
}

& $fromelf --i32 --output $hexOutput $axf
if ($LASTEXITCODE -ne 0) {
    throw "Failed to create the Intel HEX file. Staged sources retained at: $stageRoot"
}

New-Item -ItemType Directory -Force -Path $destinationDirectory | Out-Null
Copy-Item -LiteralPath $hexOutput -Destination $destination -Force
Remove-Item -LiteralPath $stageRoot -Recurse -Force
Write-Output "Flash-test HEX: $destination"
