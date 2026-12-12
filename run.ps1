param(
    [ValidateSet( 'Release', 'Debug' )]
    [string]$Configuration = 'Release',
    [string]$GameData = (Join-Path ${env:ProgramFiles(x86)} 'GOG Galaxy/Games/Syndicate Plus/SYNDICAT/DATA'),
    [switch]$SkipDataCheck,
    [string]$Profile = 'review',
    [switch]$NoSound,
    [ValidateRange( 0, 50 )]
    [int]$Mission = 0
)
$ErrorActionPreference = 'Stop'
$binDir = Join-Path $PSScriptRoot "build/windows-x64-$($Configuration.ToLowerInvariant())/game"
$exe = Join-Path $binDir 'opensynd.exe'
if ( !(Test-Path -LiteralPath $exe) )
{
    throw 'Run ./build.ps1 first (with the same Configuration).'
}
foreach ( $file in 'GAME01.DAT', 'MAP01.DAT' )
{
    if ( !(Test-Path -LiteralPath (Join-Path $GameData $file)) )
    {
        throw "Missing $file in $GameData. Pass -GameData with the original Syndicate DATA directory."
    }
}
$ini = Join-Path $binDir 'freesynd.ini'
if ( !(Test-Path -LiteralPath $ini) )
{
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'data/freesynd.ini') -Destination $ini
}
$configText = [IO.File]::ReadAllText( $ini )
$configText = [regex]::Replace( $configText, '(?m)^\s*(?:data_dir|freesynd_data_dir)\s*=.*\r?\n?', '' )
$configText += "`r`ndata_dir = $GameData`r`nfreesynd_data_dir = $(Join-Path $PSScriptRoot 'data')`r`n"
[IO.File]::WriteAllText( $ini, $configText )
if ( $Profile -notmatch '^[A-Za-z0-9_-]+$' )
{
    throw 'Profile may contain only letters, digits, underscores and hyphens.'
}
$userDir = Join-Path $PSScriptRoot "build/playtest-profiles/$Profile"
New-Item -ItemType Directory -Force $userDir | Out-Null
$userConf = Join-Path $userDir 'user.conf'
if ( !(Test-Path -LiteralPath $userConf) )
{
    [IO.File]::WriteAllText( $userConf, "test_data = true`r`nplay_intro = false`r`nfullscreen = false`r`nwindow_scale = 2`r`nlanguage = 4`r`nsave_data_dir = $(Join-Path $userDir 'save')`r`nsound_volume = 100`r`n" )
}
if ( $SkipDataCheck )
{
    Write-Warning 'CRC verification is disabled in local user.conf. Full campaign compatibility still needs testing.'
    $userText = [IO.File]::ReadAllText( $userConf )
    $userText = [regex]::Replace( $userText, '(?m)^test_data\s*=.*$', 'test_data = false' )
    [IO.File]::WriteAllText( $userConf, $userText )
}
Write-Host "Profile: $Profile"
Write-Host "Settings and saves: $userDir"
$gameArguments = @( '--ini', $binDir, '--user', $userDir )
if ( $NoSound )
{
    $gameArguments += '--nosound'
}
if ( $Mission -gt 0 )
{
    $gameArguments += @( '--mission', [string]$Mission )
}
Push-Location $binDir
try
{
    & $exe @gameArguments
    if ( $LASTEXITCODE -ne 0 )
    {
        throw "OpenSynd exited with code $LASTEXITCODE. See $binDir for logs."
    }
}
finally
{
    Pop-Location
}
