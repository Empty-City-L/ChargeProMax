$env:MSYSTEM = $null
. 'C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1'
Set-Location $PSScriptRoot
if (-not (Test-Path sdkconfig)) {
    idf.py set-target esp32s3 *> _set_target.log
}
idf.py build *> _build.log
Write-Output ('BUILD_EXIT:' + $LASTEXITCODE)
Get-Content _build.log -Tail 5
