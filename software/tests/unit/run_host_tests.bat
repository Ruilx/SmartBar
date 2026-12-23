@echo off
setlocal

where gcc >nul 2>nul
if %errorlevel% equ 0 (
    set "GCC=gcc"
) else (
    set "GCC=D:\Qt\Tools\mingw1310_64\bin\gcc.exe"
)

set "ROOT=%~dp0..\.."
set "SRC=%ROOT%\src"

call :run_core
call :run_crypto
call :run_sensor
call :run_key
call :run_factory
call :run_app
call :run_protocol
call :run_builtin_rle
endlocal
exit /b 0

:run_core
"%GCC%" -std=c11 -Wall -Wextra -Werror -I"%SRC%" smartbar_core_test.c ^
  "%SRC%\core\crc\crc16.c" "%SRC%\core\crc\crc32.c" ^
  "%SRC%\core\serialize\serialize.c" "%SRC%\core\frame\frame_ctx.c" ^
  "%SRC%\core\ringbuffer\ringbuffer.c" "%SRC%\core\transport\transport.c" ^
  "%SRC%\core\dispatch\cmd_dispatch.c" "%SRC%\core\crypto\aes128.c" ^
  "%SRC%\core\crypto\cmac.c" "%SRC%\core\auth\auth_state.c" ^
  "%SRC%\core\txn\txn_ctx.c" "%SRC%\core\cfg\cfg_validate.c" ^
  "%SRC%\core\storage\flash_layout.c" "%SRC%\core\storage\scene_record.c" ^
  "%SRC%\core\storage\storage_water.c" "%SRC%\core\scene\numeric_format.c" ^
  "%SRC%\core\scene\dyn_text.c" -o smartbar_core_test.exe
if errorlevel 1 exit /b 1
smartbar_core_test.exe
if errorlevel 1 exit /b 1
echo PASS smartbar_core_test
exit /b 0

:run_crypto
"%GCC%" -std=c11 -Wall -Wextra -Werror -I"%SRC%" smartbar_crypto_test.c ^
  "%SRC%\core\crypto\aes128.c" "%SRC%\core\crypto\cmac.c" -o smartbar_crypto_test.exe
if errorlevel 1 exit /b 1
smartbar_crypto_test.exe
if errorlevel 1 exit /b 1
echo PASS smartbar_crypto_test
exit /b 0

:run_sensor
"%GCC%" -std=c11 -Wall -Wextra -Werror -I"%SRC%" smartbar_sensor_test.c ^
  "%SRC%\core\sensor\source.c" "%SRC%\core\sensor\source_binding.c" ^
  "%SRC%\core\sensor\source_ready.c" "%SRC%\core\sensor\aht30_cache.c" ^
  "%SRC%\core\sensor\sample_scheduler.c" "%SRC%\core\sensor\temp_unit.c" ^
  "%SRC%\core\scene\numeric_format.c" -o smartbar_sensor_test.exe
if errorlevel 1 exit /b 1
smartbar_sensor_test.exe
if errorlevel 1 exit /b 1
echo PASS smartbar_sensor_test
exit /b 0

:run_key
"%GCC%" -std=c11 -Wall -Wextra -Werror -I"%SRC%" smartbar_key_test.c ^
  "%SRC%\core\key\key_state.c" -o smartbar_key_test.exe
if errorlevel 1 exit /b 1
smartbar_key_test.exe
if errorlevel 1 exit /b 1
echo PASS smartbar_key_test
exit /b 0

:run_factory
"%GCC%" -std=c11 -Wall -Wextra -Werror -I"%SRC%" smartbar_factory_test.c ^
  "%SRC%\core\key\factory_erase.c" -o smartbar_factory_test.exe
if errorlevel 1 exit /b 1
smartbar_factory_test.exe
if errorlevel 1 exit /b 1
echo PASS smartbar_factory_test
exit /b 0

:run_app
"%GCC%" -std=c11 -Wall -Wextra -Werror -I"%SRC%" smartbar_app_test.c ^
  "%SRC%\app\main_loop.c" "%SRC%\app\local_event.c" ^
  "%SRC%\app\scene_runtime.c" "%SRC%\core\ota\ota_header.c" ^
  "%SRC%\core\ota\ota_param.c" "%SRC%\core\crc\crc32.c" -o smartbar_app_test.exe
if errorlevel 1 exit /b 1
smartbar_app_test.exe
if errorlevel 1 exit /b 1
echo PASS smartbar_app_test
exit /b 0

:run_protocol
"%GCC%" -std=c11 -Wall -Wextra -Werror -I"%SRC%" smartbar_protocol_test.c ^
  "%SRC%\core\protocol\protocol.c" "%SRC%\core\frame\frame_ctx.c" ^
  "%SRC%\core\transport\transport.c" "%SRC%\core\ringbuffer\ringbuffer.c" ^
  "%SRC%\core\crc\crc16.c" "%SRC%\core\serialize\serialize.c" ^
  "%SRC%\core\storage\flash_layout.c" "%SRC%\core\scene\scene_engine.c" ^
  "%SRC%\core\scene\dyn_text.c" "%SRC%\core\scene\numeric_format.c" ^
  -o smartbar_protocol_test.exe
if errorlevel 1 exit /b 1
smartbar_protocol_test.exe
if errorlevel 1 exit /b 1
echo PASS smartbar_protocol_test
exit /b 0

:run_builtin_rle
"%GCC%" -std=c11 -Wall -Wextra -Werror -I"%SRC%" smartbar_builtin_rle_test.c ^
  "%SRC%\bsp\builtin_rle_codec.c" -o smartbar_builtin_rle_test.exe
if errorlevel 1 exit /b 1
smartbar_builtin_rle_test.exe
if errorlevel 1 exit /b 1
echo PASS smartbar_builtin_rle_test
exit /b 0
