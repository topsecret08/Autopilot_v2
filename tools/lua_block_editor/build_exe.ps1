#Requires -Version 5.1
<#
.SYNOPSIS
    Собирает one-file exe конструктора Lua-сценариев.

.DESCRIPTION
    Создаёт временное виртуальное окружение, устанавливает PyInstaller
    из requirements-build.txt, собирает LuaBlockEditor.exe и копирует его
    в папку dist рядом со скриптом.

.EXAMPLE
    .\build_exe.ps1
#>

$ErrorActionPreference = 'Stop'

$sourceDir = $PSScriptRoot
$buildDir = Join-Path $env:TEMP 'automatika-lua-block-editor-build'
$venvDir = Join-Path $buildDir 'venv'
$distDir = Join-Path $sourceDir 'dist'
$exeName = 'LuaBlockEditor.exe'

Write-Host "[1/5] Prepare build directory: $buildDir"
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
New-Item -ItemType Directory -Force -Path $distDir | Out-Null

foreach ($name in @('index.html', 'generator.js', 'launcher.py', 'requirements-build.txt')) {
    Copy-Item -LiteralPath (Join-Path $sourceDir $name) -Destination $buildDir -Force
}

Write-Host '[2/5] Create virtual environment'
& python -m venv $venvDir
$pythonExe = Join-Path $venvDir 'Scripts\python.exe'
if (-not (Test-Path -LiteralPath $pythonExe)) {
    throw "Python executable not found: $pythonExe"
}

Write-Host '[3/5] Install build requirements'
& $pythonExe -m pip install --quiet --upgrade pip
& $pythonExe -m pip install --quiet --requirement (Join-Path $buildDir 'requirements-build.txt')

Write-Host '[4/5] Build exe with PyInstaller'
Push-Location -LiteralPath $buildDir
try {
    & $pythonExe -m PyInstaller `
        --onefile `
        --noconsole `
        --clean `
        --name LuaBlockEditor `
        --add-data "index.html;." `
        --add-data "generator.js;." `
        launcher.py
    if ($LASTEXITCODE -ne 0) {
        throw "PyInstaller failed with exit code $LASTEXITCODE"
    }
}
finally {
    Pop-Location
}

Write-Host '[5/5] Copy exe to dist'
$builtExe = Join-Path $buildDir "dist\$exeName"
if (-not (Test-Path -LiteralPath $builtExe)) {
    throw "Built exe not found: $builtExe"
}
Copy-Item -LiteralPath $builtExe -Destination (Join-Path $distDir $exeName) -Force

Write-Host "Done: $(Join-Path $distDir $exeName)"
