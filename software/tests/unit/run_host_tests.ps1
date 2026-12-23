$ErrorActionPreference = "Stop"
$unitDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$softwareDir = Resolve-Path (Join-Path $unitDir "..\..")
$sourceDir = Join-Path $softwareDir "src"

$gccCommand = Get-Command gcc -ErrorAction SilentlyContinue
if ($null -ne $gccCommand) {
    $gcc = $gccCommand.Source
} else {
    $gcc = "D:\Qt\Tools\mingw1310_64\bin\gcc.exe"
}
if (-not (Test-Path $gcc)) {
    throw "gcc not found. Install GCC or update the gcc path in this script."
}

$testCases = @{
    "smartbar_core_test" = @(
        "core/crc/crc16.c",
        "core/crc/crc32.c",
        "core/serialize/serialize.c",
        "core/frame/frame_ctx.c",
        "core/ringbuffer/ringbuffer.c",
        "core/transport/transport.c",
        "core/dispatch/cmd_dispatch.c",
        "core/crypto/aes128.c",
        "core/crypto/cmac.c",
        "core/auth/auth_state.c",
        "core/txn/txn_ctx.c",
        "core/cfg/cfg_validate.c",
        "core/storage/flash_layout.c",
        "core/storage/scene_record.c",
        "core/storage/storage_water.c",
        "core/scene/numeric_format.c",
        "core/scene/dyn_text.c"
    )
    "smartbar_crypto_test" = @(
        "core/crypto/aes128.c",
        "core/crypto/cmac.c"
    )
    "smartbar_sensor_test" = @(
        "core/sensor/source.c",
        "core/sensor/source_binding.c",
        "core/sensor/source_ready.c",
        "core/sensor/aht30_cache.c",
        "core/sensor/sample_scheduler.c",
        "core/sensor/temp_unit.c",
        "core/scene/numeric_format.c"
    )
    "smartbar_key_test" = @("core/key/key_state.c")
    "smartbar_factory_test" = @("core/key/factory_erase.c")
    "smartbar_app_test" = @(
        "app/main_loop.c",
        "app/local_event.c",
        "app/scene_runtime.c",
        "core/ota/ota_header.c",
        "core/ota/ota_param.c",
        "core/crc/crc32.c"
    )
    "smartbar_protocol_test" = @(
        "core/protocol/protocol.c",
        "core/frame/frame_ctx.c",
        "core/transport/transport.c",
        "core/ringbuffer/ringbuffer.c",
        "core/crc/crc16.c",
        "core/serialize/serialize.c",
        "core/storage/flash_layout.c",
        "core/scene/scene_engine.c",
        "core/scene/dyn_text.c",
        "core/scene/numeric_format.c"
    )
    "smartbar_builtin_rle_test" = @(
        "bsp/builtin_rle_codec.c"
    )
}

foreach ($testName in $testCases.Keys) {
    $testFile = Join-Path $unitDir "$testName.c"
    $outputFile = Join-Path $unitDir "$testName.exe"
    $arguments = @("-std=c11", "-Wall", "-Wextra", "-Werror", "-I", $sourceDir, $testFile)
    foreach ($source in $testCases[$testName]) {
        $arguments += (Join-Path $sourceDir $source)
    }
    $arguments += @("-o", $outputFile)

    & $gcc $arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$testName compile failed."
    }
    & $outputFile
    if ($LASTEXITCODE -ne 0) {
        throw "$testName failed."
    }
    Write-Host "PASS $testName"
}
