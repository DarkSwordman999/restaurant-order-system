# Restaurant Order System

**A native Windows application for running a restaurant floor.**
The hall and kitchen screens carry an order from the table to the pass;
PostgreSQL restores open orders after a reboot, preserves the original
price, and counts revenue exactly once. No Qt. No Electron. No frameworks.
The whole app is one `.cpp` file.

**C++17 · WinAPI · PostgreSQL** · [Скачать Windows x64](https://github.com/DarkSwordman999/restaurant-order-system/releases/latest) · [Запустить приложение](#запуск-на-windows) · [Что проверено](#что-проверено-на-postgresql)

## Why no Qt

The application targets Windows only, so cross-platform abstractions would add little value.
Win32 and the native common controls cover the hall, kitchen and report views.
Working with window procedures and messages makes the application’s event flow explicit.
The result is a native interface without a Qt runtime or widget framework dependency.

## Why no Electron

This POS needs forms, tables and a kitchen queue, not a browser.
Using Win32 avoids packaging a Chromium runtime or a JavaScript application layer.
The executable talks to PostgreSQL directly through libpq.

## Why one file

Keeping the application in `main.cpp` makes the complete path from a button click to a SQL operation easy to trace.
The file contains the Win32 interface, database access and application-side coordination.
PostgreSQL still owns the durable state and transaction rules in `db/install.sql`.
This is a deliberate scope choice for a compact Windows application, not a rule for larger systems.

## What I learned

- Win32 is event-driven: the window procedure and `WM_COMMAND` make control events and UI state explicit.
- libpq's `PQexecParams` keeps query text separate from values; connection and result lifetimes need deliberate management.
- A transaction must protect the order's state transition, not just individual writes: the hall waits for the kitchen's final commit before closing.
- Persistence and idempotency matter together: recover an in-progress dish after restart and record revenue only once at the original order price.

## Заказ №1 · стол №1 · 1 200 ₽

| Бургер классик | Стейк Рибай травяной | Итог после закрытия |
| ---: | ---: | ---: |
| 400 ₽ | 800 ₽ | 1 заказ на 1 200 ₽ |

<table>
<tr><th>Зал видит сумму и занятый стол</th><th>Кухня видит очередь и текущее блюдо</th></tr>
<tr>
<td><img src="screenshots/hall-preview.png" alt="Зал с активным заказом на 1 200 рублей"></td>
<td><img src="screenshots/kitchen-current.png" alt="Кухня с очередью заказов и журналом приготовления"></td>
</tr>
</table>

## Что происходит, если кухня перезапустится

Бургер уже готовится, а стейк ждёт очереди. После перезапуска кухня снова видит оба блюда с их статусами. При закрытии заказа PostgreSQL считает выручку по ценам, сохранённым в заказе.

```mermaid
flowchart LR
    A["Зал<br/>Стол №1 и два блюда"] --> B["Кухня<br/>Бургер готовится"]
    B --> C[("PostgreSQL<br/>Статусы и цены")]
    C --> D["После перезапуска<br/>Кухня продолжает заказ"]
    D --> E["Закрытие<br/>1 200 ₽ и свободный стол"]
```

[Разбор работы зала и кухни в двух сессиях PostgreSQL](#что-проверено-на-postgresql)

## Что проверено на PostgreSQL

| Ситуация | Результат |
| --- | --- |
| Попытались открыть второй заказ на занятый стол | В базе остался один открытый заказ |
| Закрыли приложение во время приготовления | Новый процесс EXE восстановил готовящееся блюдо |
| Цена бургера в меню изменилась с 400 ₽ до 999 ₽ | В открытом заказе сохранилась цена 400 ₽ |
| Попытались закрыть заказ до подачи всех блюд | PostgreSQL отклонил операцию |
| Зал закрывает заказ одновременно с последней подачей на кухне | Зал ждёт фиксации кухонной транзакции. Затем закрывает заказ, стол освобождается |
| Повторили закрытие уже поданного заказа | В отчёте один заказ на 1 200 ₽ |

Проверку можно воспроизвести командой `./tools/verify.ps1`. Она создаёт отдельную БД, запускает EXE посреди приготовления и сверяет итог в SQL. Для проверки одновременной работы две независимые сессии PostgreSQL выполняют подачу и закрытие. Тест наблюдает блокировку через pg_blocking_pids, затем завершает кухонную транзакцию. [Автопроверка](tools/verify.ps1) · [Схема и правила переходов](db/install.sql)

## Запуск на Windows

1. Распакуйте ZIP и откройте PowerShell в распакованной папке.
2. Выполните db/install.sql. Скрипт создаёт схему restaurant и загружает меню.
3. Подключитесь из PowerShell. Укажите свою роль PostgreSQL и путь к установленному клиенту.

```powershell
$env:PGHOST = 'localhost'
createdb -E UTF8 -T template0 restaurant_pos
psql -X -v ON_ERROR_STOP=1 -d restaurant_pos -f db/install.sql
$env:PGDATABASE = 'restaurant_pos'
./run.ps1 -PgRoot 'C:/Program Files/PostgreSQL/18'
```

Укажите роль через PGUSER до создания базы. При необходимости задайте PGPORT и настройте pgpass.conf. Для запуска нужны доступный сервер PostgreSQL и установленный клиент с libpq.dll.

Для существующей базы: сначала сделайте резервную копию (`pg_dump`), остановите приложение и согласуйте переименование базы с администратором PostgreSQL. Затем задайте `PGDATABASE=restaurant_pos`. Сохранённые названия и цены в `order_items` остаются историческими снимками заказов; не пересоздавайте базу ради смены названия.

## Что сохраняет PostgreSQL

| Объект | Назначение |
| --- | --- |
| dining_tables, menu | Столы и опубликованные цены меню |
| shifts, orders | Открытый заказ на стол и день смены по Москве |
| order_items | Название и цена на момент заказа, текущее состояние блюда |
| kitchen_log | События приготовления, подачи и закрытия |
| daily_revenue | Число закрытых заказов и сумма по смене в копейках |

На одном столе может быть один открытый заказ. После передачи блюда попадают в очередь. Перезапуск сохраняет активное блюдо и историю кухни. Закрыть заказ можно после подачи всех позиций. При закрытии стол освобождается, а выручка вычисляется по сохранённым ценам. Повторное закрытие не меняет результат.

## Build

Интерфейс использует чистый WinAPI. Код приложения находится в одном main.cpp. Для сборки нужны MinGW-w64 x64 и клиент PostgreSQL с libpq.dll и заголовками. Для автопроверки нужен Python 3.

В Command Prompt (cmd.exe) укажите путь к PostgreSQL, добавьте его заголовки в путь поиска MinGW и выполните сборку из корня репозитория:

```cmd
set "PGROOT=C:\Program Files\PostgreSQL\18"
set "CPLUS_INCLUDE_PATH=%PGROOT%\include"
set "PATH=%PGROOT%\bin;%PATH%"
g++ -std=c++17 -O2 -Wall -static -o restaurant-pos.exe main.cpp -lcomctl32 -lgdi32 -L "%PGROOT%\bin" -l:libpq.dll
```

The database name is read from PGDATABASE (e.g. restaurant_pos).

Для автоматической проверки и запуска через существующие скрипты (артефакт сборки: `bin/Release/restaurant-pos.exe`):

```powershell
$env:PG_ROOT = 'C:/Program Files/PostgreSQL/18'
$env:PGDATABASE = 'restaurant_pos'
./tools/build.ps1
./tools/verify.ps1
./tools/run.ps1
```

Проверка использует временную PostgreSQL-базу и отдельный запуск EXE посреди приготовления. Она проверяет блокировку повторного открытия стола, запрещённые переходы, сохранение исходной цены после её изменения в меню и однократное начисление 1 200 ₽ за закрытый заказ.

[Архитектура первой версии](docs/design.md) включает схему обработки заказов, диаграммы и сценарии тестирования.
