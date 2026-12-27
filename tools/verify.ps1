param(
    [string] $PgRoot = $env:PG_ROOT,
    [string] $Exe
)

$ErrorActionPreference = 'Stop'
if (!$PgRoot) { throw 'Set PG_ROOT or pass -PgRoot to the PostgreSQL installation directory.' }
$root = Split-Path -Parent $PSScriptRoot
if (!$Exe) { $Exe = Join-Path $root 'bin/Release/restaurant-pos.exe' }
$exePath = (Resolve-Path -LiteralPath $Exe).Path
$client = Join-Path $PgRoot 'bin'
$psql = Join-Path $client 'psql.exe'
$database = 'restaurant_pos_test_' + [guid]::NewGuid().ToString('N')
$previousDatabase = $env:PGDATABASE
$previousPath = $env:Path

function Query([string] $Sql) {
    $result = & $psql -w -XAt -v ON_ERROR_STOP=1 -d $database -c $Sql
    if ($LASTEXITCODE -ne 0) { throw "PostgreSQL check failed: $Sql" }
    return ($result -join '`n').Trim()
}

function Expect([string] $Actual, [string] $Expected, [string] $Label) {
    if ($Actual -cne $Expected) { throw "$Label expected '$Expected', got '$Actual'" }
    Write-Output "OK: $Label"
}

& $psql -w -X -v ON_ERROR_STOP=1 -d postgres -c "CREATE DATABASE $database ENCODING 'UTF8' TEMPLATE template0"
if ($LASTEXITCODE -ne 0) { throw 'Could not create test database.' }
try {
    & $psql -w -X -v ON_ERROR_STOP=1 -d $database -f (Join-Path $root 'db/install.sql')
    if ($LASTEXITCODE -ne 0) { throw 'Could not install schema.' }

    $order = Query 'SELECT restaurant.open_order(1)'
    if ($order -notmatch '^\d+$') { throw 'Order was not opened.' }
    Expect (Query 'SELECT restaurant.open_order(1) IS NULL') 't' 'One open order per table'
    Expect (Query "SELECT restaurant.act($order,'send')") 'f' 'Empty order cannot be sent'
    Expect (Query "SELECT restaurant.act($order,'add',1)") 't' 'Add burger'
    Expect (Query "SELECT restaurant.act($order,'add',2)") 't' 'Add steak'
    Expect (Query "SELECT restaurant.act($order,'send')") 't' 'Send order to kitchen'
    Expect (Query "SELECT restaurant.act($order,'close')") 'f' 'Unserved order cannot close'
    Expect (Query "SELECT restaurant.act($order,'add',3)") 'f' 'Sent order cannot be edited'
    Expect (Query 'SELECT count(*) FROM restaurant.daily_revenue') '0' 'No revenue before closing'

    $env:PGDATABASE = $database
    $env:Path = "$client;$previousPath"
    $app = Start-Process -FilePath $exePath -ArgumentList "--check-cooking $order" -WindowStyle Hidden -Wait -PassThru
    Expect $app.ExitCode '0' 'Fresh EXE process restores the cooking item'

    $null = Query "UPDATE restaurant.menu SET price_kopecks=99900 WHERE id=1"
    $first = Query "SELECT id FROM restaurant.order_items WHERE order_id=$order AND menu_id=1"
    $second = Query "SELECT id FROM restaurant.order_items WHERE order_id=$order AND menu_id=2"
    Expect (Query "SELECT restaurant.act($order,'ready',$first)") 't' 'Finish first dish'
    Expect (Query "SELECT restaurant.act($order,'ready',$first)") 'f' 'Stale finish cannot change the next dish'
    Expect (Query "SELECT restaurant.act($order,'serve',$first)") 't' 'Serve first dish'
    Expect (Query "SELECT restaurant.act($order,'serve',$first)") 'f' 'Stale serve is rejected'
    Expect (Query "SELECT restaurant.act($order,'ready',$second)") 't' 'Finish automatically started second dish'
    python (Join-Path $PSScriptRoot 'check_concurrent_service.py') $psql $database $order $second
    if ($LASTEXITCODE -ne 0) { throw 'Concurrent hall and kitchen check failed.' }
    Expect (Query "SELECT restaurant.act($order,'close')") 'f' 'Duplicate close is rejected'
    Expect (Query 'SELECT orders_closed,revenue_kopecks FROM restaurant.daily_revenue') '1|120000' 'One closed order at original prices'
    Expect (Query 'SELECT restaurant.open_order(1) IS NOT NULL') 't' 'Closing frees the table'
} finally {
    $env:PGDATABASE = $previousDatabase
    $env:Path = $previousPath
    & $psql -w -X -v ON_ERROR_STOP=1 -d postgres -c "DROP DATABASE $database"
    if ($LASTEXITCODE -ne 0) { throw "Could not remove scratch database $database." }
}
