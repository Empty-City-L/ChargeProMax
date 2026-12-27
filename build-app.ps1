param([switch]$Tests)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
if (-not (Test-Path 'local.properties')) {
    $sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $env:LOCALAPPDATA 'Android/Sdk' }
    if (-not (Test-Path $sdk)) { throw 'Android SDK not found. Set ANDROID_HOME first.' }
    'sdk.dir=' + $sdk.Replace('\','/') | Set-Content -Encoding ascii 'local.properties'
}
$targets = @(':app:assembleDebug')
if ($Tests) { $targets += ':app:assembleDebugAndroidTest' }
& '.\gradlew.bat' @targets --console=plain
if ($LASTEXITCODE -ne 0) { throw "Gradle failed: $LASTEXITCODE" }
Get-FileHash '.\app\build\outputs\apk\debug\app-debug.apk' -Algorithm SHA256
