\set ON_ERROR_STOP on
\encoding UTF8
BEGIN;
CREATE SCHEMA IF NOT EXISTS restaurant;
SET LOCAL search_path = restaurant, pg_catalog;

CREATE TABLE IF NOT EXISTS dining_tables (
    id integer PRIMARY KEY,
    seats integer NOT NULL CHECK (seats > 0),
    location text NOT NULL
);
CREATE TABLE IF NOT EXISTS menu (
    id integer PRIMARY KEY,
    name text NOT NULL,
    category text NOT NULL,
    price_kopecks integer NOT NULL CHECK (price_kopecks > 0),
    active boolean NOT NULL DEFAULT true
);
CREATE TABLE IF NOT EXISTS shifts (
    business_day date PRIMARY KEY
);
CREATE TABLE IF NOT EXISTS orders (
    id integer GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    table_id integer NOT NULL REFERENCES dining_tables,
    business_day date NOT NULL REFERENCES shifts,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    sent_at timestamptz,
    closed_at timestamptz,
    CHECK (closed_at IS NULL OR sent_at IS NOT NULL)
);
CREATE UNIQUE INDEX IF NOT EXISTS one_open_order_per_table
    ON orders(table_id) WHERE closed_at IS NULL;

CREATE TABLE IF NOT EXISTS order_items (
    id integer GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    order_id integer NOT NULL REFERENCES orders,
    menu_id integer NOT NULL REFERENCES menu,
    name text NOT NULL,
    price_kopecks integer NOT NULL CHECK (price_kopecks > 0),
    status text NOT NULL DEFAULT 'waiting'
        CHECK (status IN ('waiting','cooking','ready','served'))
);
CREATE INDEX IF NOT EXISTS items_by_order ON order_items(order_id, id);
CREATE UNIQUE INDEX IF NOT EXISTS one_cooking_item
    ON order_items(order_id) WHERE status = 'cooking';

CREATE TABLE IF NOT EXISTS kitchen_log (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    order_id integer NOT NULL REFERENCES orders,
    message text NOT NULL,
    recorded_at timestamptz NOT NULL DEFAULT clock_timestamp()
);

CREATE OR REPLACE FUNCTION current_day() RETURNS date
LANGUAGE sql STABLE SET search_path = pg_catalog
AS $$ SELECT (now() AT TIME ZONE 'Europe/Moscow')::date $$;

CREATE OR REPLACE FUNCTION open_order(p_table integer) RETURNS integer
LANGUAGE plpgsql SET search_path = restaurant, pg_catalog
AS $$
DECLARE
    day date := current_day();
    opened integer;
BEGIN
    IF NOT EXISTS (SELECT FROM dining_tables WHERE id = p_table) THEN
        RETURN NULL;
    END IF;
    INSERT INTO shifts VALUES (day) ON CONFLICT DO NOTHING;
    INSERT INTO orders (table_id, business_day) VALUES (p_table, day)
    ON CONFLICT (table_id) WHERE closed_at IS NULL DO NOTHING
    RETURNING id INTO opened;
    RETURN opened;
END;
$$;

CREATE OR REPLACE FUNCTION act(p_order integer, p_action text, p_target integer DEFAULT NULL)
RETURNS boolean LANGUAGE plpgsql SET search_path = restaurant, pg_catalog
AS $$
DECLARE
    ticket orders%ROWTYPE;
    dish order_items%ROWTYPE;
    event text;
BEGIN
    SELECT * INTO ticket FROM orders WHERE id = p_order FOR UPDATE;
    IF NOT FOUND OR ticket.closed_at IS NOT NULL THEN RETURN false; END IF;

    CASE p_action
    WHEN 'add' THEN
        IF ticket.sent_at IS NOT NULL THEN RETURN false; END IF;
        INSERT INTO order_items (order_id, menu_id, name, price_kopecks)
        SELECT p_order, id, name, price_kopecks FROM menu WHERE id = p_target AND active;
        RETURN FOUND;
    WHEN 'send' THEN
        IF ticket.sent_at IS NOT NULL OR
            NOT EXISTS (SELECT FROM order_items WHERE order_id = p_order) THEN RETURN false; END IF;
        UPDATE orders SET sent_at = clock_timestamp() WHERE id = p_order;
        INSERT INTO kitchen_log(order_id, message) VALUES (p_order, 'Заказ принят на кухню');
    WHEN 'start' THEN
        IF ticket.sent_at IS NULL OR EXISTS (
            SELECT FROM order_items WHERE order_id = p_order AND status = 'cooking'
        ) THEN RETURN false; END IF;
    WHEN 'ready' THEN
        IF ticket.sent_at IS NULL THEN RETURN false; END IF;
        UPDATE order_items SET status = 'ready'
        WHERE order_id = p_order AND id = p_target AND status = 'cooking' RETURNING * INTO dish;
        IF NOT FOUND THEN RETURN false; END IF;
        event := 'Готово: ' || dish.name;
    WHEN 'serve' THEN
        IF ticket.sent_at IS NULL THEN RETURN false; END IF;
        UPDATE order_items SET status = 'served'
        WHERE order_id = p_order AND id = p_target AND status = 'ready' RETURNING * INTO dish;
        IF NOT FOUND THEN RETURN false; END IF;
        event := 'Подано: ' || dish.name;
    WHEN 'close' THEN
        IF ticket.sent_at IS NULL OR EXISTS (
            SELECT FROM order_items WHERE order_id = p_order AND status <> 'served'
        ) THEN RETURN false; END IF;
        UPDATE orders SET closed_at = clock_timestamp() WHERE id = p_order;
        event := 'Заказ закрыт';
    ELSE
        RETURN false;
    END CASE;

    IF event IS NOT NULL THEN
        INSERT INTO kitchen_log(order_id, message) VALUES (p_order, event);
    END IF;
    IF p_action IN ('send', 'start', 'ready') THEN
        UPDATE order_items SET status = 'cooking'
        WHERE id = (SELECT id FROM order_items WHERE order_id = p_order AND status = 'waiting'
                    ORDER BY id LIMIT 1)
        RETURNING * INTO dish;
        IF FOUND THEN
            INSERT INTO kitchen_log(order_id, message)
            VALUES (p_order, 'Начато приготовление: ' || dish.name);
        ELSIF p_action = 'start' THEN
            RETURN false;
        END IF;
    END IF;
    RETURN true;
END;
$$;

CREATE OR REPLACE VIEW daily_revenue AS
SELECT o.business_day, count(DISTINCT o.id) AS orders_closed, sum(i.price_kopecks) AS revenue_kopecks
FROM orders o JOIN order_items i ON i.order_id = o.id
WHERE o.closed_at IS NOT NULL GROUP BY o.business_day;

INSERT INTO dining_tables VALUES (1,4,'Зал'), (2,2,'Зал'), (3,6,'Зал'), (4,4,'Зал')
ON CONFLICT DO NOTHING;

-- Sample from https://thebull.ru/menu/ (2026-12-16), prices in kopecks.
INSERT INTO menu(id,name,category,price_kopecks) VALUES
    (1,'Бургер THE БЫК','Бургеры',40000),
    (2,'Стейк Рибай травяной','Стейки',80000),
    (3,'Баклажаны в панировке','Закуски',40000),
    (4,'Стейк Фланк','Стейки',70000),
    (5,'Чизбургер','Бургеры',40000),
    (6,'Бургер с курицей','Бургеры',40000)
ON CONFLICT DO NOTHING;
COMMIT;
