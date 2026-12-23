# SmartBar Host Unit Tests

This directory contains hardware-independent C unit tests moved from the
Copilot session workspace.

Run all tests on Windows PowerShell:

```powershell
Set-Location software/tests/unit
.\run_host_tests.ps1
```

If PowerShell script execution is blocked by local policy, use the batch runner:

```bat
run_host_tests.bat
```

Each test covers pure logic only and does not initialize CH582F hardware or
upload firmware.

The protocol test covers USB PING, CAP and DISP_RECT frame ACK/NACK behavior.

Use the PC serial tool for real COM-port binary frame verification:

```powershell
Set-Location software
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 ping
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 cap
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 disp 10 20 2 1 red
```
