param([switch]$Play)
$ErrorActionPreference = 'Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
$previous = $env:RTA_TEST_LEGACY_ROOM_DLL
try {
    $out = Join-Path (Resolve-Path engine/build) 'five-seats'
    # Keep test-only service objects and binaries out of normal release builds.
    dotnet build Rooms -c Release --artifacts-path "$out/control" -o "$out/normal"
    if ($LASTEXITCODE) { throw 'Control service build failed' }
    dotnet build Rooms -c Release --artifacts-path "$out/experiment" -o "$out/service" -p:DefineConstants=ROOM_TESTS
    if ($LASTEXITCODE) { throw 'Test service build failed' }
    dotnet build Tests/RoomTests -c Release --artifacts-path "$out/test" -o "$out/client"
    if ($LASTEXITCODE) { throw 'Client build failed' }
    & ./engine/tools/portable/llvm-mingw/bin/clang++.exe -std=c++20 -O2 -static -shared -Iengine/runtime/include Tests/RoomTests/FiveArena.cpp -o "$out/client/FiveArena.dll"
    if ($LASTEXITCODE) { throw 'Arena build failed' }
    $env:RTA_TEST_LEGACY_ROOM_DLL = "$out/normal/Rooms.dll"
    dotnet "$out/client/RoomTests.dll" --five-disabled
    if ($LASTEXITCODE) { throw 'Normal service failed isolation check' }
    $env:RTA_TEST_LEGACY_ROOM_DLL = "$out/service/Rooms.dll"
    $mode = if ($Play) { '--five-play' } else { '--five' }
    dotnet "$out/client/RoomTests.dll" $mode
    if ($LASTEXITCODE) { throw 'Five-seat relay test failed' }
} finally {
    $env:RTA_TEST_LEGACY_ROOM_DLL = $previous
    Pop-Location
}
