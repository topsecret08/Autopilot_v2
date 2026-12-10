# Сборка Automatika.exe. Запускать из корня репозитория:
#   powershell -ExecutionPolicy Bypass -File tools\configurator\build_exe.ps1
$ErrorActionPreference = "Stop"
python -m pip install -r tools/configurator/requirements.txt pyinstaller
python -m PyInstaller --noconfirm --onefile --windowed --name Automatika `
    --icon tools/automatika.ico --add-data "tools/automatika.ico;tools" `
    --add-data "tools/configurator/assets;tools/configurator/assets" `
    --add-data "tools/hmi_designer/app.js;tools/hmi_designer" `
    --add-data "tools/hmi_designer/apparatus.js;tools/hmi_designer" `
    --add-data "tools/hmi_designer/index.html;tools/hmi_designer" `
    --add-data "tools/hmi_designer/style.css;tools/hmi_designer" `
    --add-data "tools/hmi_designer/schema.py;tools/hmi_designer" `
    --add-data "tools/hmi_designer/serve.py;tools/hmi_designer" `
    --add-data "tools/hmi_designer/import_parts.py;tools/hmi_designer" `
    --add-data "tools/lua_block_editor/index.html;tools/lua_block_editor" `
    --add-data "tools/lua_block_editor/generator.js;tools/lua_block_editor" `
    --collect-data esptool --collect-all tksvg `
    --collect-all tkwebview2 --collect-all webview --collect-all pythonnet `
    --collect-all clr_loader --collect-all PIL --hidden-import clr `
    --paths . tools/automatika_app.py
Write-Host "Готово: dist\Automatika.exe"
