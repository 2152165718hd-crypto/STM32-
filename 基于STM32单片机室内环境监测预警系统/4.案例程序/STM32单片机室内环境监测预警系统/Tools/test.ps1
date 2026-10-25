param([string]$Compiler)
$ErrorActionPreference='Stop'
if(!$Compiler) {
    foreach($candidate in @('gcc','clang','tcc')) {
        $command=Get-Command $candidate -ErrorAction SilentlyContinue | Select-Object -First 1
        if($command) { $Compiler=$command.Source; break }
    }
}
if(!$Compiler) { throw 'Install GCC, Clang or TinyCC, or provide -Compiler <path>.' }
$projectRoot=Split-Path -Parent $PSScriptRoot
Push-Location $projectRoot
try {
    New-Item -ItemType Directory -Force -Path 'Output/Tests' | Out-Null
    $resultsPath=Join-Path $projectRoot 'Output/Tests/results.txt'
    Set-Content -LiteralPath $resultsPath -Value 'Final Release host verification' -Encoding utf8
    $shared=@('Common/text_format.c','Common/config_model.c','Common/config_codec.c','Common/date_time.c','Common/crc16.c','Common/sensor_format.c')
    $sensors=@('BSP/aht30.c','BSP/bmp280.c','BSP/dc01.c','BSP/mq135.c')
    $driverMocks=@('Tests/stubs/hal_io.c','Tests/stubs/sensor_bus.c')
    $suites=@(
        @{Name='product'; Sources=$shared+$sensors+$driverMocks+@('App/app_logic.c','Services/Storage/storage_format.c','Services/Storage/storage_service.c','Services/Cloud/cloud_codec.c','Services/Actuator/actuator_service.c','Tests/test_product.c')},
        @{Name='cloud'; Sources=$shared+@('App/app_logic.c','Services/Cloud/cloud_codec.c','Services/Cloud/cloud_service.c','Tests/test_cloud.c')},
        @{Name='at24c256'; Sources=@('BSP/at24c256.c','Tests/stubs/hal_io.c','Tests/test_at24c256.c')},
        @{Name='services'; Sources=$shared+@('Services/Sensor/sensor_service.c','Services/Time/time_service.c','Services/Actuator/actuator_service.c','Tests/test_services.c')},
        @{Name='bsp'; Sources=$sensors+$driverMocks+@('BSP/at24c256.c','BSP/pcf8563.c','BSP/fan.c','BSP/buzzer.c','BSP/led.c','Tests/test_bsp.c')},
        @{Name='soft_i2c'; Sources=@('BSP/soft_i2c.c','Tests/stubs/hal_io.c','Tests/test_soft_i2c.c')}
    )
    foreach($suite in $suites) {
        $sources=$suite.Sources
        $executable='Output/Tests/test_'+$suite.Name+'.exe'
        & $Compiler -Wall -Werror -DONENET_CONFIG_HAS_PLACEHOLDER_CREDENTIALS=0 -I Tests/stubs -I . -I Middlewares/OneNet_MQTT @sources -o $executable
        if($LASTEXITCODE) { throw ($suite.Name+' host test build failed') }
        & $executable | Tee-Object -FilePath $resultsPath -Append
        if($LASTEXITCODE) { throw ($suite.Name+' host tests failed') }
    }
    python -B Tests/test_board_state.py
    if($LASTEXITCODE) { throw 'SWD decoder tests failed' }
    Add-Content -LiteralPath $resultsPath -Value 'PASS 4 SWD decoder tests (synthetic SRAM, no hardware access)'
    python -B Tools/verify_architecture.py | Tee-Object -FilePath $resultsPath -Append
    if($LASTEXITCODE) { throw 'Architecture checks failed' }
} finally { Pop-Location }
