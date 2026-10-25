param(
    [ValidateSet('Release','Debug','Test','Dependencies','Verify')][string]$Target = 'Release',
    [string]$ToolsRoot = 'D:\Android_APP_Development Tools'
)
$ErrorActionPreference = 'Stop'
$sourceRoot = Split-Path -Parent $PSScriptRoot
$buildRoot = Join-Path $ToolsRoot 'build-workspaces\environment-monitor'
$jdkRoot = Join-Path $ToolsRoot 'Java\jdk-17'
$sdkRoot = Join-Path $ToolsRoot 'Android\Sdk'
$cacheRoot = Join-Path $ToolsRoot 'Gradle\gradle-user-home'
$gradleRoots = @(Get-ChildItem -LiteralPath (Join-Path $cacheRoot 'wrapper\dists\gradle-8.11.1-all') -Directory -Filter 'gradle-8.11.1' -Recurse -ErrorAction SilentlyContinue)
if (!$gradleRoots) { throw '未找到 Gradle 8.11.1，请安装对应 Gradle Wrapper 分发包。' }
$gradleBat = Join-Path $gradleRoots[0].FullName 'bin\gradle.bat'
foreach ($required in @($jdkRoot,$sdkRoot,$gradleBat)) { if (!(Test-Path -LiteralPath $required)) { throw "工具未找到：$required" } }
New-Item -ItemType Directory -Path $buildRoot -Force | Out-Null
$privateRoot = Join-Path $sourceRoot '.private'
New-Item -ItemType Directory -Path $privateRoot -Force | Out-Null
& python -X utf8 -B (Join-Path $PSScriptRoot 'export_connection.py') --embed
if ($LASTEXITCODE -ne 0) { throw 'APK 内置云平台参数生成失败' }
$signingFile = Join-Path $privateRoot 'signing.properties'
if (!(Test-Path -LiteralPath $signingFile)) {
    $signingBytes = New-Object byte[] 32
    [System.Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($signingBytes)
    $signingPassword = [Convert]::ToBase64String($signingBytes)
    $oldSigningPassword = $env:ENVIRONMENT_SIGN_PASS
    try {
        $env:ENVIRONMENT_SIGN_PASS = $signingPassword
        & (Join-Path $jdkRoot 'bin\keytool.exe') -genkeypair -keystore (Join-Path $privateRoot 'environment-monitor.jks') -alias environment-monitor -keyalg RSA -keysize 3072 -validity 10000 -storetype PKCS12 -storepass:env ENVIRONMENT_SIGN_PASS -keypass:env ENVIRONMENT_SIGN_PASS -dname 'CN=Environment Monitor, OU=Graduation Project, O=don1ng, C=CN' -noprompt
        if ($LASTEXITCODE -ne 0) { throw '签名密钥生成失败' }
        @("storeFile=.private/environment-monitor.jks", "storePassword=$signingPassword", "keyAlias=environment-monitor", "keyPassword=$signingPassword") | Set-Content -LiteralPath $signingFile -Encoding ascii
    } finally { $env:ENVIRONMENT_SIGN_PASS = $oldSigningPassword }
}
# Copy only this project's sources into an ASCII directory. Do not touch other workspaces.
foreach ($entry in @('settings.gradle.kts','build.gradle.kts','gradle.properties','app','gradle','gradlew','gradlew.bat','.private')) {
    $entryPath = Join-Path $sourceRoot $entry
    if (Test-Path -LiteralPath $entryPath) { Copy-Item -LiteralPath $entryPath -Destination $buildRoot -Force -Recurse }
}
('sdk.dir=' + $sdkRoot.Replace('\','/')) | Set-Content -LiteralPath (Join-Path $buildRoot 'local.properties') -Encoding ascii
$oldJavaHome = $env:JAVA_HOME
$oldAndroidSdk = $env:ANDROID_HOME
try {
    $env:JAVA_HOME = $jdkRoot
    $env:ANDROID_HOME = $sdkRoot
    [string[]]$tasks = @(switch ($Target) {
        'Release' { @(':app:assembleRelease') }
        'Debug' { @(':app:assembleDebug') }
        'Test' { @(':app:testDebugUnitTest') }
        'Dependencies' { @(':app:dependencies','--configuration','debugRuntimeClasspath') }
        'Verify' { @(':app:testDebugUnitTest',':app:lintRelease',':app:assembleRelease',':app:assembleDebug',':app:assembleDebugAndroidTest') }
    })
    & $gradleBat --project-dir $buildRoot --gradle-user-home $cacheRoot @tasks --console=plain
    if ($LASTEXITCODE -ne 0) { throw "Gradle 构建失败：$LASTEXITCODE" }
    if ($Target -in @('Release','Verify')) {
        $deliveryRoot = Join-Path $sourceRoot 'delivery'
        New-Item -ItemType Directory -Path $deliveryRoot -Force | Out-Null
        $versionMatch = [regex]::Match((Get-Content -LiteralPath (Join-Path $sourceRoot 'app\build.gradle.kts') -Raw), 'versionName\s*=\s*"([^"]+)"')
        if (!$versionMatch.Success) { throw '未找到 App 版本号' }
        $apkName = 'environment-monitor-' + $versionMatch.Groups[1].Value + '.apk'
        $apkPath = Join-Path $deliveryRoot $apkName
        Copy-Item -LiteralPath (Join-Path $buildRoot 'app\build\outputs\apk\release\app-release.apk') -Destination $apkPath -Force
        ((Get-FileHash -LiteralPath $apkPath -Algorithm SHA256).Hash.ToLower() + '  ' + $apkName) | Set-Content -LiteralPath (Join-Path $deliveryRoot 'SHA256SUMS.txt') -Encoding ascii
        & (Join-Path $sdkRoot 'build-tools\35.0.0\apksigner.bat') verify --verbose --print-certs $apkPath | Set-Content -LiteralPath (Join-Path $deliveryRoot 'apk-signature.txt') -Encoding utf8
        if ($LASTEXITCODE -ne 0) { throw 'APK 签名核验失败' }
        if ($Target -eq 'Verify') {
            $resultsRoot = Join-Path $deliveryRoot 'test-results'
            New-Item -ItemType Directory -Path $resultsRoot -Force | Out-Null
            Get-ChildItem -LiteralPath (Join-Path $buildRoot 'app\build\test-results\testDebugUnitTest') -Filter 'TEST-*.xml' | Copy-Item -Destination $resultsRoot -Force
            Copy-Item -LiteralPath (Join-Path $buildRoot 'app\build\reports\lint-results-release.xml') -Destination $resultsRoot -Force
        }
        Write-Host "APK：$apkPath"
    }
} finally { $env:JAVA_HOME = $oldJavaHome; $env:ANDROID_HOME = $oldAndroidSdk }
