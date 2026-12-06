-- 座位订单。同一用户同时只能有一张 open 单。金额以分为单位。

create table if not exists billing_orders (
  id text primary key,
  user_id text not null,
  sku text not null,
  amount_fen integer not null check (amount_fen > 0),
  state text not null check (state in ('open', 'granted', 'void')),
  seat_until timestamptz,
  created_at timestamptz not null default clock_timestamp(),
  granted_at timestamptz
);

create unique index if not exists billing_orders_one_open
  on billing_orders (user_id) where state = 'open';
