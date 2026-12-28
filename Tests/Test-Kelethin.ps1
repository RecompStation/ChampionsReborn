# Developer-only trial. Uses a fresh card and a local indexed CON installation.
param(
    [ValidateSet('USA','Europe')][string]$HostRegion = 'USA',
    [ValidateSet('USA','Europe')][string]$DonorRegion = $HostRegion,
    [string]$DonorRoot,
    [string]$ImportFrom,
    [string[]]$Travel,
    [string[]]$Route,
    [ValidateSet('village','patrol','shop','guard','baskets','edge','fall','portal','quest','forest','caves','clear','gear','walk','respawn','journey','campaign','faydark','greetings','thareil','checkpoint','act-checkpoints','campaign-checkpoint','pending-checkpoint','cancel-checkpoint','acceptance')][string]$Arrival = 'village',
    [switch]$RtaControl,
    [switch]$Party,
    [switch]$Checkpoints,
    [switch]$KeepArtifacts,
    [switch]$Automated
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$discs = @(Get-ChildItem -LiteralPath (Join-Path $root 'isos') -File -Filter "*Arms*$HostRegion*.iso")
if ($discs.Count -ne 1) { throw "Expected one Return to Arms $HostRegion ISO in isos." }
if (!$DonorRoot) {
    $edition = if ($DonorRegion -eq 'USA') { 'us' } else { 'eu' }
    $DonorRoot = Join-Path $root "engine/build/con-test-$edition"
}
if (!(Test-Path -LiteralPath (Join-Path $DonorRoot 'con.json'))) {
    throw 'Specify -DonorRoot with an indexed CON directory containing con.json.'
}
$python = Join-Path $root 'engine/tools/portable/python/python.exe'
$arguments = @('-B', (Join-Path $root 'engine/tests/con_entry.py'), $discs[0].FullName, $DonorRoot, '--arrival', $Arrival.ToLowerInvariant())
if ($Route) { $arguments += @('--route') + $Route }
if ($Travel) { $arguments += @('--travel') + $Travel }
if ($ImportFrom) { $arguments += @('--import-from', $ImportFrom) }
if ($RtaControl) { $arguments += '--rta-control' }
if ($Party) { $arguments += '--party' }
if ($Checkpoints) { $arguments += '--checkpoints' }
if ($KeepArtifacts) { $arguments += "--keep-artifacts" }
if (!$Automated) { $arguments += '--play' }
& $python @arguments
if ($LASTEXITCODE) { throw "Kelethin test failed with exit code $LASTEXITCODE." }
