param([switch]$Web, [switch]$Debug, [switch]$Check)
$ErrorActionPreference = 'Stop'
$taskRoot = Split-Path -Parent $PSScriptRoot
$taskVersion = [regex]::Match((Get-Content -LiteralPath (Join-Path $taskRoot 'pubspec.yaml') -Raw), '(?m)^version:\s*([^+\s]+)').Groups[1].Value
if (-not $taskVersion) { throw 'App version is missing' }
if (-not $Check) {
    & python (Join-Path $PSScriptRoot 'prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Branding preparation failed' }
}
$taskTools = 'D:\Android_APP_DevTools'
if (-not (Test-Path -LiteralPath $taskTools)) { $taskTools = 'D:\Android_APP_Development Tools' }
$env:JAVA_HOME = Join-Path $taskTools 'Java\jdk-17'
$env:ANDROID_HOME = Join-Path $taskTools 'Android\Sdk'
$env:ANDROID_SDK_ROOT = $env:ANDROID_HOME
$env:GRADLE_USER_HOME = Join-Path $taskTools 'Gradle\user-home'
$env:PUB_CACHE = Join-Path $taskTools 'Flutter\pub-cache'
$taskFlutter = Join-Path $taskTools 'Flutter\flutter\bin\flutter.bat'
# Windows gen_snapshot cannot consume this project's Chinese source path.
# Source remains in the project; only the build cache uses an ASCII directory.
$taskStage = Join-Path $taskTools 'build-workspaces\stm32-eg800k-fieldlink'
New-Item -ItemType Directory -Path $taskStage -Force | Out-Null
& robocopy.exe $taskRoot $taskStage /E /XD build .dart_tool .gradle .kotlin output 交付 .idea .git /XF *.private.json local.properties /NFL /NDL /NJH /NJS /NP
if ($LASTEXITCODE -ge 8) { throw 'Source staging failed' }
# A previous single-device build left a private define file in this reusable
# workspace. No build command accepts private defines; remove any stale copies
# as well so that future manual builds cannot accidentally reuse them.
$taskStageFull = [System.IO.Path]::GetFullPath($taskStage).TrimEnd('\')
Get-ChildItem -LiteralPath $taskStageFull -Filter '*.private.json' -File -Recurse -Force | ForEach-Object {
    $taskPrivatePath = [System.IO.Path]::GetFullPath($_.FullName)
    if (-not $taskPrivatePath.StartsWith($taskStageFull + '\', [System.StringComparison]::OrdinalIgnoreCase)) {
        throw 'Private-file cleanup escaped the build workspace'
    }
    Remove-Item -LiteralPath $taskPrivatePath -Force
}
Push-Location -LiteralPath $taskStage
try {
    & $taskFlutter pub get
    if ($LASTEXITCODE -ne 0) { throw 'Dependency resolution failed' }
    Copy-Item -LiteralPath 'pubspec.lock' -Destination (Join-Path $taskRoot 'pubspec.lock') -Force
    if ($Check) {
        & $taskFlutter analyze
        if ($LASTEXITCODE -ne 0) { throw 'Static analysis failed' }
        & $taskFlutter test --reporter expanded
    }
    elseif ($Web) { & $taskFlutter build web --release --no-wasm-dry-run }
    elseif ($Debug) { & $taskFlutter build apk --debug }
    else { & $taskFlutter build apk --release }
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    if ($Web) {
        $taskWebOut = Join-Path $taskRoot 'build\web'
        New-Item -ItemType Directory -Path $taskWebOut -Force | Out-Null
        Copy-Item -Path 'build\web\*' -Destination $taskWebOut -Recurse -Force
    }
    elseif (-not $Check) {
        $taskVariant = if ($Debug) { 'debug' } else { 'release' }
        $taskDelivery = Join-Path $taskRoot '交付'
        New-Item -ItemType Directory -Path $taskDelivery -Force | Out-Null
        Copy-Item -LiteralPath "build\app\outputs\flutter-apk\app-$taskVariant.apk" -Destination (Join-Path $taskDelivery "FieldLink-$taskVersion-$taskVariant.apk") -Force
    }
} finally { Pop-Location }
