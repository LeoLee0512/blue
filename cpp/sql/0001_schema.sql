-- 蓝稿 C++ 合并 schema（对标 migrations/0001–0013，供原生服务使用）
-- 与现有 Neon 库可共存；生产切流前用同一套表。

create table if not exists "user" (
  id text primary key,
  name text not null,
  email text not null unique,
  "emailVerified" boolean not null default false,
  image text,
  "createdAt" timestamptz not null default now(),
  "updatedAt" timestamptz not null default now()
);

create table if not exists session (
  id text primary key,
  "expiresAt" timestamptz not null,
  token text not null unique,
  "createdAt" timestamptz not null default now(),
  "updatedAt" timestamptz not null default now(),
  "ipAddress" text,
  "userAgent" text,
  "userId" text not null references "user"(id) on delete cascade
);

create table if not exists account (
  id text primary key,
  "accountId" text not null,
  "providerId" text not null,
  "userId" text not null references "user"(id) on delete cascade,
  "accessToken" text,
  "refreshToken" text,
  "idToken" text,
  "accessTokenExpiresAt" timestamptz,
  "refreshTokenExpiresAt" timestamptz,
  scope text,
  password text,
  "createdAt" timestamptz not null default now(),
  "updatedAt" timestamptz not null default now()
);

create table if not exists verification (
  id text primary key,
  identifier text not null,
  value text not null,
  "expiresAt" timestamptz not null,
  "createdAt" timestamptz,
  "updatedAt" timestamptz
);

create table if not exists "rateLimit" (
  id text primary key,
  key text not null,
  count integer not null,
  "lastRequest" bigint not null
);

create table if not exists wallets (
  user_id text primary key,
  balance integer not null default 0,
  hosted_calls integer not null default 0,
  updated_at timestamptz not null default now()
);

create table if not exists ledger (
  id serial primary key,
  user_id text not null,
  delta integer not null,
  reason text not null,
  created_at timestamptz not null default now()
);
create index if not exists ledger_user_idx on ledger (user_id, id desc);

create table if not exists profiles (
  user_id text primary key,
  provider text not null default 'custom',
  base_url text not null default '',
  model text not null default '',
  api_key text not null default '',
  skills text not null default '',
  plugins text not null default '',
  wild integer not null default 0,
  web_on integer not null default 0,
  thinking text not null default 'mid',
  context_used integer not null default 0,
  plan text not null default 'free',
  plan_until timestamptz
);

create table if not exists novels (
  id text primary key,
  user_id text not null,
  title text not null,
  genre text not null default '',
  logline text not null default '',
  premise text not null default '',
  style_notes text not null default '',
  so_far text not null default '',
  transcript text not null default '',
  ledger text not null default '',
  commentary text not null default '',
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now()
);
create index if not exists novels_user_idx on novels (user_id);

create table if not exists outline_nodes (
  id text primary key,
  novel_id text not null,
  user_id text not null,
  parent_id text,
  kind text not null,
  title text not null,
  summary text not null default '',
  sort_order integer not null default 0,
  status text not null default 'draft'
);
create index if not exists outline_novel_idx on outline_nodes (novel_id, sort_order);

create table if not exists chapters (
  id text primary key,
  novel_id text not null,
  user_id text not null,
  node_id text,
  title text not null,
  body text not null default '',
  fact text not null default '',
  sort_order integer not null default 0,
  updated_at timestamptz not null default now()
);
create index if not exists chapters_novel_idx on chapters (novel_id, sort_order);

create table if not exists characters (
  id text primary key,
  novel_id text not null,
  user_id text not null,
  name text not null,
  role text not null default '',
  bio text not null default '',
  sort_order integer not null default 0
);
create index if not exists characters_novel_idx on characters (novel_id, sort_order);

create table if not exists messages (
  id text primary key,
  novel_id text not null,
  user_id text not null,
  role text not null,
  content text not null,
  tool_name text,
  created_at timestamptz not null default now()
);
create index if not exists messages_novel_idx on messages (novel_id, created_at);

create table if not exists voice_docs (
  user_id text primary key,
  portrait_md text not null default '',
  touch_md text not null default '',
  preference_md text not null default '',
  updated_at timestamptz not null default now()
);

create table if not exists source_texts (
  id text primary key,
  user_id text not null,
  kind text not null,
  title text not null,
  created_at timestamptz not null default now()
);
create index if not exists source_texts_user_idx on source_texts (user_id, created_at desc);

create table if not exists usage_days (
  user_id text not null,
  day text not null,
  tokens integer not null default 0,
  user_chars integer not null default 0,
  ai_chars integer not null default 0,
  primary key (user_id, day)
);

create table if not exists pieces (
  id text primary key,
  user_id text not null,
  kind text not null,
  title text not null,
  body text not null default '',
  updated_at timestamptz not null default now()
);
create index if not exists pieces_user_idx on pieces (user_id, kind, updated_at desc);

create table if not exists shares (
  id text primary key,
  user_id text not null,
  author_name text not null default '',
  kind text not null,
  title text not null,
  body text not null default '',
  source_id text not null default '',
  created_at timestamptz not null default now()
);
create index if not exists shares_recent_idx on shares (created_at desc);

create table if not exists chapter_versions (
  id text primary key,
  chapter_id text not null,
  novel_id text not null,
  user_id text not null,
  parent_id text,
  title text not null,
  body text not null default '',
  fact text not null default '',
  seq bigserial not null,
  created_at timestamptz not null default clock_timestamp()
);
create index if not exists chapter_versions_chapter_idx on chapter_versions (chapter_id, seq);
