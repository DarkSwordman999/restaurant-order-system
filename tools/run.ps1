param(
    [string] $PgRoot = $env:PG_ROOT,
    [string] $Exe
)

$ErrorActionPreference = 'Stop'
if (!$PgRoot) { throw 'Set PG_ROOT or pass -PgRoot to the PostgreSQL installation directory.' }
if (!$Exe) {
    $Exe = Join-Path $PSScriptRoot 'TheBull.exe'
    if (!(Test-Path -LiteralPath $Exe -PathType Leaf)) {
        $Exe = Join-Path (Split-Path -Parent $PSScriptRoot) 'bin/Release/TheBull.exe'
    }
}
$client = Join-Path $PgRoot 'bin'
if (!(Test-Path -LiteralPath (Join-Path $client 'libpq.dll') -PathType Leaf)) {
    throw "libpq.dll is missing in $client"
}
$previousDatabase = $env:PGDATABASE
$previousPath = $env:Path
try {
    if (!$env:PGDATABASE) { $env:PGDATABASE = 'the_bull' }
    $env:Path = "$client;$previousPath"
    Start-Process -FilePath (Resolve-Path -LiteralPath $Exe).Path
} finally {
    $env:Path = $previousPath
    $env:PGDATABASE = $previousDatabase
}
