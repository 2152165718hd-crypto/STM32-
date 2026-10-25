param([string]$Keil='D:\Program Files (x86)\KEIL\MDK\UV4\UV4.exe')
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$projectPath=Join-Path $projectRoot 'Projects\MDK_ARM\Project.uvprojx'
if(!(Test-Path -LiteralPath $Keil)) { throw "Keil executable missing: $Keil" }
$configPath=Join-Path $projectRoot 'Core\project_config.h'
$buildTarget='Release'
$logDir=Join-Path $projectRoot 'Output\Release'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$logPath=Join-Path $logDir 'build.log'
$configSnapshot=Join-Path $logDir 'project_config.h'
if(Test-Path -LiteralPath $configSnapshot) { Remove-Item -LiteralPath $configSnapshot }
$configHash=(Get-FileHash -LiteralPath $configPath -Algorithm SHA256).Hash
$arguments='-r "'+$projectPath+'" -t "'+$buildTarget+'" -o "'+$logPath+'"'
$process=Start-Process -FilePath $Keil -ArgumentList $arguments -WindowStyle Hidden -PassThru
if(!$process.WaitForExit(60000)) { throw "Build still running (PID $($process.Id)); inspect $logPath" }
$log=Get-Content -LiteralPath $logPath -Raw
$log -split "`r?`n" | Where-Object { $_ -match 'warning|Program Size|Error\(s\)|Target not created|Build Time' }
$log -split "`r?`n" | Where-Object { $_ -match 'Error:|error:' } | Select-Object -First 8
if($process.ExitCode -gt 1 -or $log -notmatch '0 Error\(s\), 0 Warning\(s\)' -or $log -match 'Target not created') {
    throw "Build $buildTarget failed; inspect $logPath"
}
if((Get-FileHash -LiteralPath $configPath -Algorithm SHA256).Hash -ne $configHash) {
    throw 'project_config.h changed during the build; rebuild before verification'
}
Copy-Item -LiteralPath $configPath -Destination $configSnapshot
