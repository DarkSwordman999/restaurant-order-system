"""Integration check in a dedicated empty restaurant test database (psycopg2)."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from uuid import uuid4

import psycopg2


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", help="isolated database initialized with db/install.sql")
    args = parser.parse_args()
    with psycopg2.connect(dbname=args.database) as conn:
        with conn.cursor() as cur:
            cur.execute("SELECT count(*) FROM restaurant.orders")
            if cur.fetchone()[0]:
                raise RuntimeError("Only a new, empty test database is supported")

    def command(key, action, order, target=0):
        with psycopg2.connect(dbname=args.database) as conn:
            with conn.cursor() as cur:
                cur.execute("SELECT restaurant.execute_once(%s,%s,%s,%s)", (key, action, order, target))
                return cur.fetchone()[0]

    def rows(sql, params=()):
        with psycopg2.connect(dbname=args.database) as conn:
            with conn.cursor() as cur:
                cur.execute(sql, params)
                return cur.fetchall()

    key = str(uuid4())
    order = command(key, "open", 1)
    assert order > 0 and command(key, "open", 1) == order
    assert command(str(uuid4()), "open", 1) == 0
    key = str(uuid4())
    # Two independent concurrent connections execute a single logical add.
    with ThreadPoolExecutor(max_workers=2) as pool:
        assert list(pool.map(lambda _: command(key, "add", order, 1), range(2))) == [1, 1]
    assert rows("SELECT count(*) FROM restaurant.order_items WHERE order_id=%s", (order,)) == [(1,)]
    # Committed response deliberately discarded, followed by reconnect and retry.
    assert command(key, "add", order, 1) == 1
    try:
        command(key, "add", order, 2)
    except psycopg2.errors.InvalidParameterValue:
        pass
    else:
        raise AssertionError("Mismatching replay was accepted")
    rollback_key = str(uuid4())
    with psycopg2.connect(dbname=args.database) as conn:
        with conn.cursor() as cur:
            cur.execute("SELECT restaurant.execute_once(%s,'add',%s,2)", (rollback_key, order))
            assert cur.fetchone()[0] == 1
        conn.rollback()
    assert rows("SELECT count(*) FROM restaurant.command_receipts WHERE request_id=%s", (rollback_key,)) == [(0,)]
    assert rows("SELECT count(*) FROM restaurant.order_items WHERE order_id=%s", (order,)) == [(1,)]
    assert command(rollback_key, "add", order, 2) == 1
    key = str(uuid4())
    assert command(key, "send", order) == command(key, "send", order) == 1
    items = rows("SELECT id FROM restaurant.order_items WHERE order_id=%s ORDER BY id", (order,))
    for (item,) in items:
        for action in ("ready", "serve"):
            key = str(uuid4())
            assert command(key, action, order, item) == command(key, action, order, item) == 1
    key = str(uuid4())
    assert command(key, "close", order) == command(key, "close", order) == 1
    assert rows("SELECT orders_closed,revenue_kopecks FROM restaurant.daily_revenue") == [(1, 120000)]
    assert rows("SELECT count(*) FROM restaurant.kitchen_log WHERE order_id=%s", (order,)) == [(8,)]
    print("OK: concurrent replay, acknowledgement loss, signature, rollback, state transitions and revenue")


if __name__ == "__main__":
    main()
