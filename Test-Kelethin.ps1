# Developer-only trial. Uses a fresh card and a local indexed CON installation.
param(
    [ValidateSet('USA','Europe')][string]$HostRegion = 'USA',
    [ValidateSet('USA','Europe')][string]$DonorRegion = $HostRegion,
    [string]$DonorRoot,
    [string]$ImportFrom,
    [string[]]$Travel,
    [string[]]$Route,
    [ValidateSet('village','patrol','shop','guard','baskets','edge','fall','portal','quest','forest','caves','clear','gear','walk','respawn','journey','campaign','faydark','greetings','thareil','checkpoint','act-checkpoints','campaign-checkpoint','pending-checkpoint','acceptance')][string]$Arrival = 'village',
    [switch]$RtaControl,
    [switch]$Party,
    [switch]$Checkpoints,
    [switch]$Automated
)
$ErrorActionPreference = 'Stop'
$discs = @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'isos') -File -Filter "*Arms*$HostRegion*.iso")
if ($discs.Count -ne 1) { throw "Expected one Return to Arms $HostRegion ISO in isos." }
if (!$DonorRoot) {
    $edition = if ($DonorRegion -eq 'USA') { 'us' } else { 'eu' }
    $DonorRoot = Join-Path $PSScriptRoot "engine/build/con-test-$edition"
}
if (!(Test-Path -LiteralPath (Join-Path $DonorRoot 'con.json'))) {
    throw 'Specify -DonorRoot with an indexed CON directory containing con.json.'
}
$python = Join-Path $PSScriptRoot 'engine/tools/portable/python/python.exe'
$arguments = @('-B', (Join-Path $PSScriptRoot 'engine/tests/con_entry.py'), $discs[0].FullName, $DonorRoot, '--arrival', $Arrival.ToLowerInvariant())
if ($Route) { $arguments += @('--route') + $Route }
if ($Travel) { $arguments += @('--travel') + $Travel }
if ($ImportFrom) { $arguments += @('--import-from', $ImportFrom) }
if ($RtaControl) { $arguments += '--rta-control' }
if ($Party) { $arguments += '--party' }
if ($Checkpoints) { $arguments += '--checkpoints' }
if (!$Automated) { $arguments += '--play' }
& $python @arguments
if ($LASTEXITCODE) { throw "Kelethin test failed with exit code $LASTEXITCODE." }
