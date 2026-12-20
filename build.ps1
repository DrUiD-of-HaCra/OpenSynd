param(
    [ValidateSet( 'Release', 'Debug' )]
    [string]$Configuration = 'Release',
    [switch]$Test,
    [string]$DependencyCache = ''
)
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if ( !(Test-Path -LiteralPath $vswhere) )
{
    throw 'Visual Studio Installer (vswhere.exe) is required.'
}
$vsRoot = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ( !$vsRoot )
{
    throw 'Install Visual Studio with Desktop development with C++ and a Windows SDK.'
}
$devCmd = Join-Path $vsRoot 'Common7/Tools/VsDevCmd.bat'
$devEnvironment = & $env:ComSpec /d /s /c "`"$devCmd`" -arch=x64 -host_arch=x64 >nul && set"
if ( $LASTEXITCODE -ne 0 )
{
    throw 'Visual Studio developer environment initialization failed.'
}
foreach ( $line in $devEnvironment )
{
    if ( $line -match '^([^=]+)=(.*)$' )
    {
        [Environment]::SetEnvironmentVariable( $Matches[1], $Matches[2], 'Process' )
    }
}
$cmake = Join-Path $vsRoot 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
$ninja = Join-Path $vsRoot 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
$venv = Join-Path $PSScriptRoot 'build/tools/venv'
$conan = Join-Path $venv 'Scripts/conan.exe'
if ( !(Test-Path -LiteralPath $conan) )
{
    & python -m venv $venv
    if ( $LASTEXITCODE -ne 0 )
    {
        throw 'Python 3 is required to create the local Conan environment.'
    }
    & (Join-Path $venv 'Scripts/python.exe') -m pip install 'conan==2.33.0'
    if ( $LASTEXITCODE -ne 0 )
    {
        throw 'Conan installation failed.'
    }
}
$env:PATH = "$(Join-Path $venv 'Scripts');$env:PATH"
$env:CONAN_HOME = if ( $DependencyCache )
{
    [IO.Path]::GetFullPath( $DependencyCache )
}
else
{
    Join-Path $PSScriptRoot 'build/conan-cache'
}
$buildDir = Join-Path $PSScriptRoot "build/windows-x64-$($Configuration.ToLowerInvariant())"
& $cmake -S $PSScriptRoot -B $buildDir -G Ninja `
    "-DCMAKE_BUILD_TYPE=$Configuration" "-DCMAKE_MAKE_PROGRAM=$ninja" `
    '-DFREESYND_ARCH=x64' `
    "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=$PSScriptRoot/cmake/conan_provider.cmake" `
    '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' '-DBUILD_TESTING=ON' '-DFREESYND_BUILD_TESTS=ON'
if ( $LASTEXITCODE -ne 0 )
{
    throw 'CMake configuration failed.'
}
$targets = @( 'opensynd' )
if ( $Test )
{
    $targets += @( 'test-engine', 'test-kernel', 'audio_test', 'campaign_test', 'display_test', 'settings_test', 'emissive_test', 'environment_test',
        'debug_test', 'gameplay_input_test', 'session_tape_test', 'frame_limiter_test', 'scaling_settings_test' )
}
& $cmake --build $buildDir --target $targets --parallel 8
if ( $LASTEXITCODE -ne 0 )
{
    throw 'Build failed.'
}
if ( $Test )
{
    & (Join-Path (Split-Path $cmake) 'ctest.exe') --test-dir $buildDir --output-on-failure
    if ( $LASTEXITCODE -ne 0 )
    {
        throw 'Tests failed.'
    }
}
Write-Host "Built: $buildDir/game/opensynd.exe"
