param(
    [string] $PgRoot = $env:PG_ROOT,
    [string] $Compiler = 'g++'
)

$ErrorActionPreference = 'Stop'
if (!$PgRoot) { throw 'Set PG_ROOT or pass -PgRoot to the PostgreSQL installation directory.' }
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path $root 'bin/Release'
New-Item -ItemType Directory -Force $output | Out-Null
$exe = Join-Path $output 'restaurant-pos.exe'
$options = @('-std=c++17', '-O2', '-Wall', '-s', '-static', '-mwindows',
    "-I$(Join-Path $PgRoot 'include')", (Join-Path $root 'main.cpp'),
    (Join-Path $PgRoot 'bin/libpq.dll'), '-o', $exe, '-lcomctl32', '-lgdi32')
& $Compiler @options
if ($LASTEXITCODE -ne 0) { throw "MinGW build failed ($LASTEXITCODE)." }
Write-Output $exe
