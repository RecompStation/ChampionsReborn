# The checkout compiler calculates the official fingerprint on each game launch.
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $version = (Get-Content -LiteralPath VERSION -Raw).Trim()
    dotnet publish Rooms/Rooms.csproj -c Release -o engine/build/local-relay
    if ($LASTEXITCODE) { throw 'Local room service build failed' }
    dotnet publish Launcher/Champions.csproj -c Release -o Launcher/out "-p:Version=$version" "-p:GameplayHash="
    if ($LASTEXITCODE) { throw 'Development launcher publish failed' }
    $launcher = Join-Path $PSScriptRoot 'Launcher/out/ChampionsReborn.exe'
    $check = Start-Process -FilePath $launcher -ArgumentList '--check-development' -WindowStyle Hidden -Wait -PassThru
    if ($check.ExitCode) { throw 'Expected a development launcher without a fixed gameplay fingerprint.' }
    Copy-Item -LiteralPath $launcher -Destination ChampionsReborn.exe -Force
    Write-Host 'Development launcher ready. Start a new game session to load content changes.'
} finally { Pop-Location }
