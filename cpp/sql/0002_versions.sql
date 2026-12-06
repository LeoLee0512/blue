-- 章节版本链。seq 在同一事务里也单调，避免 now() 冻结导致头节点判错。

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
