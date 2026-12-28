# Restaurant Order System

**Retry safety:** after upgrading the schema, the application retries an unconfirmed action using the same UUID; the atomic receipt prevents duplicate order items or closing an order twice. [Migration and integration test](docs/design.md).

[Русский →](README.md)

**A native Windows application for running a restaurant floor.**
The hall and kitchen screens carry an order from the table to the pass. PostgreSQL restores open orders after a reboot, preserves the original price, and counts revenue exactly once. No Qt. No Electron. No frameworks. The whole application is one `.cpp` file.

![Restaurant POS: hall, kitchen, order closing and recovery after process restart](screenshots/restaurant-pos-demo.gif)

**C++17 · WinAPI · PostgreSQL** · [Download Windows x64](https://github.com/DarkSwordman999/restaurant-order-system/releases/latest) · [Run the application](#running-on-windows) · [What was tested](#what-was-tested-on-postgresql)

## Why no Qt

The application targets Windows only, so cross-platform abstractions bring little benefit here.
Win32 and the native common controls cover the hall, kitchen, and reporting screens.
Window procedures and messages make event handling explicit.
As a result, the interface works without a Qt runtime dependency.

## Why no Electron

A restaurant POS needs forms, tables, and a kitchen queue, not a browser.
Win32 avoids packaging Chromium and a JavaScript application layer.
The application interacts with PostgreSQL directly through libpq.

## Why all the code is in one file

In `main.cpp`, the complete path from a button click to a SQL statement is easy to trace.
It contains the Win32 interface, database access, and application coordination.
PostgreSQL owns durable state and transaction rules; its schema is in `db/install.sql`.
This is a deliberate choice for a compact Windows application, not a universal rule for larger systems.

## What I learned

- Win32 is event-driven: the window procedure and `WM_COMMAND` make control event handling explicit.
- libpq's `PQexecParams` separates SQL text from parameters; connection and result lifetimes need deliberate management.
- A transaction must protect an order's state transition, not just individual writes: the hall waits for the kitchen's final transaction to commit.
- Recovery and idempotency complement each other: an in-progress dish is restored after a reboot, and revenue is counted only once at the original price.

## Order #1 · Table #1 · RUB 1,200

| Classic burger | Grass-fed ribeye steak | Result after closing |
| ---: | ---: | ---: |
| RUB 400 | RUB 800 | 1 order for RUB 1,200 |

<table>
<tr><th>The hall sees the total and the occupied table</th><th>The kitchen sees the queue and the current dish</th></tr>
<tr>
<td><img src="screenshots/hall-preview.png" alt="Hall with an active order for 1,200 rubles"></td>
<td><img src="screenshots/kitchen-current.png" alt="Kitchen with the order queue and cooking log"></td>
</tr>
</table>

## What happens if the kitchen restarts

The burger is already cooking, and the steak is waiting. After restarting, the kitchen sees both dishes with their statuses again. When the order closes, PostgreSQL calculates revenue using the prices stored in that order.

```mermaid
flowchart LR
    A["Hall<br/>Table #1 and two dishes"] --> B["Kitchen<br/>Burger is cooking"]
    B --> C[("PostgreSQL<br/>Statuses and prices")]
    C --> D["After restart<br/>Kitchen resumes the order"]
    D --> E["Close<br/>RUB 1,200 and a free table"]
```

[Hall and kitchen behavior in two PostgreSQL sessions](#what-was-tested-on-postgresql)

## What was tested on PostgreSQL

| Scenario | Result |
| --- | --- |
| Tried to open a second order for an occupied table | Only one open order remained in the database |
| Closed the application while a dish was cooking | A new EXE process restored the dish in progress |
| The burger's menu price changed from RUB 400 to RUB 999 | The open order retained the RUB 400 price |
| Tried to close an order before every dish was served | PostgreSQL rejected the operation |
| The hall closes the order while the kitchen serves the final dish | The hall waits for the kitchen transaction to commit, then closes the order and frees the table |
| Tried to close the same order again | The report contains one order for RUB 1,200 |

Reproduce the verification with `./tools/verify.ps1`. It creates a separate database, launches the EXE while a dish is cooking, and checks the result in SQL. Two independent PostgreSQL sessions perform serving and closing; the test observes the lock via pg_blocking_pids, then commits the kitchen transaction. [Automated verification](tools/verify.ps1) · [Schema and transition rules](db/install.sql)

## Running on Windows

1. Unpack the ZIP and open PowerShell in its directory.
2. Execute db/install.sql. The script creates the restaurant schema and loads the menu.
3. Connect from PowerShell. Specify your PostgreSQL role and the installed client path.

```powershell
$env:PGHOST = 'localhost'
createdb -E UTF8 -T template0 restaurant_pos
psql -X -v ON_ERROR_STOP=1 -d restaurant_pos -f db/install.sql
$env:PGDATABASE = 'restaurant_pos'
./run.ps1 -PgRoot 'C:/Program Files/PostgreSQL/18'
```

Set PGUSER to your role before creating the database. If necessary, set PGPORT and configure pgpass.conf. A reachable PostgreSQL server and an installed client with libpq.dll are required.

For an existing database, make a backup first (`pg_dump`), stop the application, and arrange the database rename with your PostgreSQL administrator. Then set `PGDATABASE=restaurant_pos`. The stored names and prices in `order_items` remain historical order snapshots; do not recreate the database just to change its name.

## What PostgreSQL persists

| Object | Purpose |
| --- | --- |
| dining_tables, menu | Tables and published menu prices |
| shifts, orders | Open order for a table and the Moscow-time business day |
| order_items | Name and price at order time, and current dish status |
| kitchen_log | Cooking, serving, and closing events |
| daily_revenue | Number of closed orders and total shift revenue in kopecks |

A table can have one open order. Once sent, dishes enter the kitchen queue. Restarting preserves the active dish and the kitchen history. An order can be closed only after all items have been served. Closing frees the table, and revenue is calculated from stored prices. Repeated closing does not alter the result.

## Build and automated verification

The interface uses pure WinAPI. All application code is in main.cpp. Building requires MinGW-w64 x64 and a PostgreSQL client with libpq.dll and headers. Automated verification requires Python 3.

In Command Prompt (cmd.exe), specify the PostgreSQL installation path, add its headers to the MinGW include path, and compile from the repository root:

```cmd
set "PGROOT=C:\Program Files\PostgreSQL\18"
set "CPLUS_INCLUDE_PATH=%PGROOT%\include"
set "PATH=%PGROOT%\bin;%PATH%"
g++ -std=c++17 -O2 -Wall -static -o restaurant-pos.exe main.cpp -lcomctl32 -lgdi32 -L "%PGROOT%\bin" -l:libpq.dll
```

The database name is read from PGDATABASE (e.g. restaurant_pos).

For automated verification and launch using the existing scripts (build artifact: `bin/Release/restaurant-pos.exe`):

```powershell
$env:PG_ROOT = 'C:/Program Files/PostgreSQL/18'
$env:PGDATABASE = 'restaurant_pos'
./tools/build.ps1
./tools/verify.ps1
./tools/run.ps1
```

Verification uses a temporary PostgreSQL database and a separate EXE process while a dish is cooking. It checks duplicate table opening, forbidden transitions, the original price after a menu price change, and the one-time recording of RUB 1,200 for a closed order.

[First-version architecture](docs/design.md) includes the order-processing design, diagrams, and test scenarios.

**Clean Windows build:** the exact compilation command passed on a fresh Windows Server 2025 GitHub-hosted runner with MinGW-w64 15.2 and PostgreSQL 17 (the installed version on the runner; the local path above is an example for PostgreSQL 18). The job resets the preconfigured compiler and PostgreSQL variables and produces `restaurant-pos.exe`. [Verification log](https://github.com/DarkSwordman999/restaurant-order-system/actions/runs/52152974312).
