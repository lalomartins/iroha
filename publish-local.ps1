# Publish the Iroha SDK locally for development and testing.

param(
    [string]$Platform = 'windows',
    [string]$Architecture = 'x64',
    [ValidateSet('debug', 'release')]
    [string]$Mode = 'release',
    [string[]]$ConfigureOptions = @()
)

$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
$previousConfig = $env:XMAKE_CONFIGDIR
$env:XMAKE_CONFIGDIR = Join-Path $PSScriptRoot 'build/sdk-config'
try {
    xmake f -p $Platform -a $Architecture -m $Mode --iroha-sdk=y -o build/sdk-build @ConfigureOptions
    if ($LASTEXITCODE -ne 0) { throw 'Could not configure Iroha' }

    xmake build clockwork-qt
    if ($LASTEXITCODE -ne 0) { throw 'Could not build Clockwork and its Qt adapter' }
    xmake build parlay
    if ($LASTEXITCODE -ne 0) { throw 'Could not build Parlay' }

    foreach ($component in 'iroha', 'clockwork', 'clockwork-qt', 'parlay') {
        xmake install --packages=n -o "build/sdk/$Platform/$Architecture/$Mode/$component" $component
        if ($LASTEXITCODE -ne 0) { throw "Could not publish $component" }
    }
    Copy-Item -LiteralPath 'build-rules/sdk-packages.lua', 'build-rules/qt-android-apk.lua' -Destination 'build/sdk'
    $alephSdk = Join-Path $PSScriptRoot 'build/sdk/aleph'
    New-Item -ItemType Directory -Force -Path $alephSdk | Out-Null
    Copy-Item -LiteralPath 'aleph/rules/aleph/xmake.lua', 'aleph/rules/aleph/build.lua', 'aleph/rules/aleph/transform.lua' -Destination $alephSdk
} finally {
    $env:XMAKE_CONFIGDIR = $previousConfig
    Pop-Location
}
