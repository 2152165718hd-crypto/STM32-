param(
    [string]$ToolsRoot = 'D:\Android_APP_DevTools',
    [string]$AvdName = 'EnvironmentMonitor_QA_API34',
    [int]$Port = 5580
)
$ErrorActionPreference = 'Continue'
$emulatorRoot = Join-Path $ToolsRoot 'Android\EmulatorCompat\emulator'
$env:ANDROID_HOME = Join-Path $ToolsRoot 'Android\Sdk'
$env:ANDROID_AVD_HOME = Join-Path $ToolsRoot 'Android\avd'
$env:ANDROID_USER_HOME = Join-Path $ToolsRoot 'Android\user-home'
$env:ANDROID_EMU_SKIP_GPU_CHECKS = '1'
$env:PATH = "$emulatorRoot;$emulatorRoot\lib64;$env:PATH"
$logRoot = Join-Path $ToolsRoot 'build-workspaces'
& (Join-Path $emulatorRoot 'qemu\windows-x86_64\qemu-system-x86_64-headless.exe') -avd $AvdName -no-window -gpu swiftshader_indirect -feature '-Vulkan' -no-snapshot -no-boot-anim -no-audio -no-metrics -idle-grpc-timeout 0 -port $Port *> (Join-Path $logRoot 'environment-monitor-emulator-shell.log')
$LASTEXITCODE | Set-Content -LiteralPath (Join-Path $logRoot 'environment-monitor-emulator-exit.txt')
