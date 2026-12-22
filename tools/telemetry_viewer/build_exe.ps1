# Собрать самостоятельный TelemetryStudio.exe (Windows 10/11).
# Запускать можно из любой папки:
#   powershell -ExecutionPolicy Bypass -File tools\telemetry_viewer\build_exe.ps1
$ErrorActionPreference = "Stop"
$ScriptDir = $PSScriptRoot
Push-Location $ScriptDir
try {
    python -m pip install -r requirements.txt pyinstaller
    if ($LASTEXITCODE -ne 0) { throw "Не удалось установить зависимости сборки." }

    $PyInstallerArgs = @(
        "--noconfirm",
        "--clean",
        "--onefile",
        "--windowed",
        "--name", "TelemetryStudio",
        "--icon", "..\autopilot.ico",
        (Join-Path $ScriptDir "..\autopilot.ico"),
        "--workpath", "build",
        "--specpath", "build",
        "--collect-all", "PySide6",
        "--collect-all", "pyqtgraph",
        "--hidden-import", "PySide6.QtWebSockets",
        "--hidden-import", "PySide6.QtNetwork",
        "--paths", ".",
        "telemetry_viewer.py"
    )
    python -m PyInstaller @PyInstallerArgs
    if ($LASTEXITCODE -ne 0) { throw "PyInstaller завершился с ошибкой $LASTEXITCODE." }

    $Exe = Join-Path $ScriptDir "dist\TelemetryStudio.exe"
    if (-not (Test-Path $Exe)) { throw "Файл не создан: $Exe" }
    Write-Host "Готово: $Exe"
}
finally {
    Pop-Location
}
