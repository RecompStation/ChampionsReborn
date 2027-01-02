# Run from a reviewed checkout after editing VERSION.
param([switch]$PrepareOnly)
$ErrorActionPreference = 'Stop'
$oldPreview=$env:CHAMPIONS_PREPARE_ONLY
Push-Location $PSScriptRoot
try {
    $version = (Get-Content -LiteralPath VERSION -Raw).Trim()
    if ($version -cnotmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$') {
        throw 'Use a numeric VERSION such as 0.1.0'
    }
    $python = if (Test-Path engine/tools/portable/python/python.exe) {
        (Resolve-Path engine/tools/portable/python/python.exe).Path
    } else { 'python' }
    $gameplay = & $python -I -B engine/scripts/rta_content.py --fingerprint Content
    if ($LASTEXITCODE -or $gameplay -cnotmatch '^[a-f0-9]{64}$') { throw 'Invalid gameplay reference' }
    $env:CHAMPIONS_PREPARE_ONLY=if ($PrepareOnly) { '1' } else { '0' }
    $output=if ($PrepareOnly) { 'engine/build/release-preview' } else { '.' }
    dotnet publish Launcher/Champions.csproj "-p:GameplayHash=$gameplay" -c Release -o "$output/Launcher/release" "-p:Version=$version"
    if ($LASTEXITCODE) { throw 'Launcher publish failed' }
    foreach ($script in 'Packaging/package.py','Linux/package_linux.py','engine/tests/rta_build_cache.py','engine/tests/con_cache_test.py','Tests/UpdateTests.py','engine/tests/rta_cloud_test.py') {
        & $python $script
        if ($LASTEXITCODE) { throw "$script failed" }
    }
    if ($PrepareOnly) {
        Get-FileHash "$output/Champions-Setup.zip","$output/Champions-Setup-Linux.tar.gz"
        return
    }
    & $python -I -B engine/scripts/rta_content.py --record-release Content $gameplay
    if ($LASTEXITCODE) { throw 'Could not record official save compatibility' }
    Write-Host "For GitHub release v$version upload only these two assets"
    Get-FileHash Champions-Setup.zip,Champions-Setup-Linux.tar.gz | Format-List Path,Hash
} finally { $env:CHAMPIONS_PREPARE_ONLY=$oldPreview; Pop-Location }
