param([string]$ProbeSerial='52FF6D064985565331090387',
      [string]$StLink='D:\Program Files (x86)\STMicroelectronics\STM32 ST-LINK Utility\ST-LINK Utility\ST-LINK_CLI.exe')
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$firmware=Join-Path $projectRoot 'Output\Release\Objects\Project.hex'
if(!(Test-Path -LiteralPath $firmware)) { throw 'Build Release first' }
if(!(Test-Path -LiteralPath $StLink)) { throw "ST-Link CLI missing: $StLink" }
Push-Location $projectRoot
try {
    & $StLink -c "SN=$ProbeSerial" SWD -P $firmware -V after_programming -Rst -Run | Tee-Object -FilePath 'Output\Release\flash.log'
    if($LASTEXITCODE -ne 0) { throw "ST-Link programming failed" }
    $log=Get-Content -LiteralPath 'Output\Release\flash.log' -Raw
    if($log -notmatch 'Verification\.\.\.OK') { throw 'Missing programming verification' }
} finally { Pop-Location }
