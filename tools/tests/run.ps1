[CmdletBinding()]
param([string]$PlatformToolset = 'v145', [switch]$Sanitizer, [string]$MsBuild = 'msbuild',
      [string]$OutputDirectory = '', [string[]]$Suite = @(), [switch]$Rebuild)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$suites = @('debug_logic','ui_smoke','target_runtime','physics_shapes','primary_keyboard','release_update','dma_runtime','config_runtime','maps','asset_runtime','webradar_runtime')
if ($Sanitizer) { $suites = @('debug_logic','target_runtime','config_runtime','maps','webradar_runtime') }
$runIntegration = -not $Sanitizer -and (-not $Suite.Count -or 'target_runtime' -in $Suite)
$buildTarget = if ($Rebuild) { '/t:Rebuild' } else { '/t:Build' }
if ($Suite.Count) {
    foreach ($requested in $Suite) { if ($requested -notin $suites) { throw "Unknown suite: $requested" } }
    $suites = @($suites | Where-Object { $_ -in $Suite })
}
if ($OutputDirectory) { $OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory) }
Push-Location $root
try {
    foreach ($suite in $suites) {
        $project = Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot $suite) -Filter '*.vcxproj' | Select-Object -First 1
        if (-not $project) { throw "Missing test project: $suite" }
        $arguments = @($project.FullName,$buildTarget,'/m:2','/p:Configuration=Release','/p:Platform=x64',"/p:PlatformToolset=$PlatformToolset",'/v:minimal','/nologo')
        $targetName = $project.BaseName
        if ($Sanitizer) {
            $arguments += "/p:ForceImportAfterCppTargets=$PSScriptRoot\asan.props"
            if (-not $OutputDirectory) { $arguments += "/p:OutDir=$env:LOCALAPPDATA\KevqDMA\Build\tests\asan\$($project.BaseName)\" }
            $arguments += "/p:IntDir=$env:LOCALAPPDATA\KevqDMA\Build\obj\asan\$($project.BaseName)\"
            $toolchain = (& $MsBuild $project.FullName /p:Configuration=Release /p:Platform=x64 "/p:PlatformToolset=$PlatformToolset" /getProperty:VCToolsInstallDir).Trim()
            $runtimeDir = Join-Path $toolchain 'bin\Hostx64\x64'
            $sanitizerDll = Join-Path $runtimeDir 'clang_rt.asan_dynamic-x86_64.dll'
            if (-not (Test-Path -LiteralPath $sanitizerDll -PathType Leaf)) { throw 'MSVC AddressSanitizer runtime is not installed' }
            $sanitizerDependencies = @($sanitizerDll)
            if (-not (Test-Path -LiteralPath "$env:SystemRoot\System32\vcruntime140_1.dll" -PathType Leaf)) {
                $toolchainInfo = Get-Item -LiteralPath $toolchain
                $version = [version]$toolchainInfo.Name
                $redistRoot = Join-Path $toolchainInfo.Parent.Parent.Parent.FullName 'Redist\MSVC'
                $matchingRedist = Get-ChildItem -LiteralPath $redistRoot -Directory | Where-Object {
                    $_.Name.StartsWith("$($version.Major).$($version.Minor).", [StringComparison]::Ordinal)
                } | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
                if (-not $matchingRedist) { throw 'Matching x64 MSVC redistributable was not found' }
                $crtName = "Microsoft.VC$($PlatformToolset.TrimStart('v')).CRT"
                $sanitizerDependencies += @(Get-ChildItem -LiteralPath (Join-Path $matchingRedist.FullName "x64\$crtName") -Filter 'vcruntime140*.dll' -File | Select-Object -ExpandProperty FullName)
            }
        }
        if ($OutputDirectory) {
            $targetName = if ($Sanitizer) { "KevqDMA.asan.$($project.BaseName)" } else { "KevqDMA.check.$($project.BaseName)" }
            $arguments += @("/p:OutDir=$OutputDirectory\", "/p:TargetName=$targetName")
        }
        & $MsBuild @arguments
        if ($LASTEXITCODE) { throw "Build failed: $suite ($LASTEXITCODE)" }
        $folder = Join-Path $env:LOCALAPPDATA 'KevqDMA\Build\tests\Release'
        if ($Sanitizer) { $folder = Join-Path $env:LOCALAPPDATA "KevqDMA\Build\tests\asan\$($project.BaseName)" }
        if ($suite -eq 'dma_runtime' -and -not $Sanitizer) { $folder = Join-Path $env:LOCALAPPDATA 'KevqDMA\Build\tests\dma_runtime' }
        if ($OutputDirectory) { $folder = $OutputDirectory }
        $binary = Join-Path $folder ($targetName + '.exe')
        if (-not (Test-Path -LiteralPath $binary)) { throw "Missing test binary: $binary" }
        $stagedRuntimeFiles = @()
        try {
            if ($Sanitizer) {
                foreach ($dependency in $sanitizerDependencies) {
                    $runtimeFile = Join-Path $folder ([IO.Path]::GetFileName($dependency))
                    if (Test-Path -LiteralPath $runtimeFile) {
                        if ((Get-FileHash -LiteralPath $dependency).Hash -ne (Get-FileHash -LiteralPath $runtimeFile).Hash) {
                            throw "Different runtime already present: $runtimeFile"
                        }
                    } else {
                        Copy-Item -LiteralPath $dependency -Destination $runtimeFile
                        $stagedRuntimeFiles += $runtimeFile
                    }
                }
            }
            if ($suite -eq 'webradar_runtime') {
                & $binary --diagnostics-only
                if ($LASTEXITCODE) { throw "Menu diagnostics failed ($LASTEXITCODE)" }
            }
            & $binary
        } finally {
            foreach ($runtimeFile in $stagedRuntimeFiles) { Remove-Item -LiteralPath $runtimeFile }
        }
        if ($LASTEXITCODE) { throw "Tests failed: $suite ($LASTEXITCODE)" }
    }
    if ($runIntegration) {
        $integrationFlags = @()
        $integrationBinary = Join-Path $env:LOCALAPPDATA 'KevqDMA\Build\tests\Release\target_input_tests.exe'
        if ($OutputDirectory) {
            $integrationFlags = @("/p:OutDir=$OutputDirectory\", '/p:TargetName=KevqDMA.check.target_input_tests')
            $integrationBinary = Join-Path $OutputDirectory 'KevqDMA.check.target_input_tests.exe'
        }
        & $MsBuild tools/tests/target_runtime/target_runtime_tests.vcxproj $buildTarget /m:2 /p:Configuration=Release /p:Platform=x64 "/p:PlatformToolset=$PlatformToolset" /p:TargetInputIntegration=true /v:minimal /nologo @integrationFlags
        if ($LASTEXITCODE) { throw 'Target/input build failed' }
        & $integrationBinary
        if ($LASTEXITCODE) { throw 'Target/input tests failed' }
    }
} finally { Pop-Location }
