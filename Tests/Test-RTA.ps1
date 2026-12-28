param([switch]$KeepArtifacts)

$previousSaves = $env:RTA_SAVES
$success = $false
$run = $null
Push-Location -LiteralPath (Join-Path (Split-Path -Parent $PSScriptRoot) engine) -ErrorAction Stop
try {
    $build = (Resolve-Path -LiteralPath .\build -ErrorAction Stop).Path
    $id = "smoke-$([Guid]::NewGuid().ToString('N'))"
    $run = New-Item -ItemType Directory -Path (Join-Path $build $id) -ErrorAction Stop
    $env:RTA_SAVES = $run.FullName
    $frames = New-Item -ItemType Directory -Path (Join-Path $run.FullName frames) -ErrorAction Stop
    $log = Join-Path $run.FullName test.log
    $a=@('--press','300:start')
    foreach($n in 6..19){$a+=@('--press',"$($n*100):cross")}
    foreach($n in 0..19){$a+=@('--press',"$($n*10+2000):right:5")}
    $a+=@('--press','2300:cross','--press','2400:cross')
    foreach($k in 0..6){$a+=@('--press',"$($k*22+2500):right:6")}
    foreach($k in 0..5){$a+=@('--press',"$($k*22+2700):down:6")}
    $a+=@('--press','2900:right:7')
    foreach($n in 30..58){$a+=@('--press',"$($n*100):cross",'--press',"$($n*100+50):start")}
    .\build\native-rta\ps2run.exe --no-record --disc games/rta/disc.iso --game-dir games/rta --memcard (Join-Path $run.FullName test.ps2) --frames 6000 --frames-dir $frames.FullName --frame-every 300 @a 2>&1 | Out-File $log
    Get-Content $log -Tail 4
    if ($LASTEXITCODE -ne 0) { throw "Smoke test failed ($LASTEXITCODE)" }
    $success = $true
} finally {
    $env:RTA_SAVES = $previousSaves
    Pop-Location
    if ($run -and ($KeepArtifacts -or !$success)) {
        Write-Host "Test artifacts in $($run.FullName)"
    } elseif ($run) {
        $run.Refresh()
        if ($run.Exists -and $run.Parent.FullName -eq $build -and $run.Name -eq $id -and
            -not ($run.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            Remove-Item -LiteralPath $run.FullName -Recurse -Force
        }
    }
}
