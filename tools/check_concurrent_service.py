"""Verify that the hall waits for the kitchen's final serve transaction."""

import argparse
import os
import subprocess
import time
from uuid import uuid4


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("psql")
    parser.add_argument("database")
    parser.add_argument("order", type=int)
    parser.add_argument("item", type=int)
    args = parser.parse_args()
    command = [args.psql, "-w", "-XAtq", "-v", "ON_ERROR_STOP=1", "-d", args.database]
    stamp = uuid4().hex[:12]
    kitchen_name, hall_name = f"restaurant_kitchen_{stamp}", f"restaurant_hall_{stamp}"

    def session(name):
        return subprocess.Popen(
            command, env=dict(os.environ, PGAPPNAME=name), stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        )

    kitchen = session(kitchen_name)
    hall = session(hall_name)
    try:
        kitchen.stdin.write(
            "BEGIN; SET LOCAL statement_timeout = '15s'; "
            f"SELECT restaurant.act({args.order},'serve',{args.item});\n"
        )
        kitchen.stdin.flush()

        def wait_for(sql, label):
            deadline = time.monotonic() + 8
            while time.monotonic() < deadline:
                result = subprocess.run(
                    command + ["-c", sql], check=True, capture_output=True,
                    text=True, timeout=5,
                )
                if result.stdout.strip() == "t":
                    return
                if kitchen.poll() is not None or hall.poll() is not None:
                    break
                time.sleep(0.05)
            raise RuntimeError(label)

        wait_for(
            "SELECT EXISTS (SELECT FROM pg_stat_activity "
            f"WHERE application_name='{kitchen_name}' AND state='idle in transaction' "
            "AND query LIKE '%restaurant.act%')",
            "Kitchen did not hold an open transaction",
        )
        hall.stdin.write(f"SET statement_timeout = '15s'; SELECT restaurant.act({args.order},'close');\n")
        hall.stdin.flush()
        wait_for(
            "SELECT EXISTS (SELECT FROM pg_stat_activity h JOIN pg_stat_activity k "
            "ON k.pid = ANY(pg_blocking_pids(h.pid)) "
            f"WHERE h.application_name='{hall_name}' AND k.application_name='{kitchen_name}')",
            "Hall did not wait for the kitchen lock",
        )
        kitchen_out, kitchen_error = kitchen.communicate("COMMIT;\n", timeout=10)
        hall_out, hall_error = hall.communicate(timeout=10)
        if kitchen.returncode or hall.returncode or (kitchen_out.strip(), hall_out.strip()) != ("t", "t"):
            raise RuntimeError(
                f"Expected both actions to succeed: kitchen={kitchen_out}{kitchen_error}, "
                f"hall={hall_out}{hall_error}"
            )
        print("OK: hall waited for the kitchen and closed the order after the final serve committed")
    finally:
        for process in (hall, kitchen):
            if process.poll() is None:
                process.kill()
            process.communicate()


if __name__ == "__main__":
    main()
