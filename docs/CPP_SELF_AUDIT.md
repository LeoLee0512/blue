# C++ 重写自查（2026-03-07 Asia/Shanghai）

对照 Node 实现与 Codex 评论，对 `cpp/` 做的问题扫描与处置。

| 严重度 | 问题 | 状态 |
| --- | --- | --- |
| 高 | Cookie 子串匹配可被 `evil_langao_session` 影响 | **已修** `extract_cookie` 精确名 |
| 高 | HMAC-only 会话无法注销失效 | **已修** DB `session` 表 + logout |
| 高 | 注销后 `ensure_account` 可重建档案 | **已修** `ACCOUNT_GONE` |
| 高 | `/assets` 路径穿越 | **已修**（上轮）+ symlink 拒绝 |
| 中 | bootstrap 丢掉 sources/usage；detail 丢掉 messages | **已修** |
| 中 | 标题按字节截断 / 默认「未命名」 | **已修** 码点 clip + 空书名报错 |
| 中 | 密钥箱 hex ≠ Node base64url | **已修**（上轮） |
| 中 | 单 PGconn + 大线程池 | **缓解** mutex + pool=4；连接池待 P2 |
| 中 | 无 DB 仍可「假写入」 | **已修** auth 开时拒绝启动/写接口 503 |
| 中 | 生产弱密钥 | **已修** `LANGAO_ENV=production` 断言 |
| 低 | `RAND_bytes` 未检查 | **已修** |
| 低 | HMAC 非恒定时间比较 | **已修** `CRYPTO_memcmp` |
| 待办 | 邮件验证/重置、settings 封存 API Key、Agent 工具循环 | P1b / P2 |
| 待办 | 错误码与 Node `client-error.ts` 完全对齐 | P1b |
| 说明 | 免费一本限制 | Node `FREE_FOR_ALL` 当前不生效，C++ 同样不拦 |

## 2026-12-07 · 版本链 / 流式提交自查

对照 `docs/CPP_THEORY.md` 把这次新代码再扫了一遍。下面「已修」是本轮写完后改掉的。

| 严重度 | 问题 | 状态 |
| --- | --- | --- |
| 高 | 近名一旦命中就返回，断线被吞掉 | **已修** 每个姓名至多一条，然后再算断线 |
| 高 | 同一事务里 `now()` 相同，版本头可能判错 | **已修** `seq bigserial` |
| 高 | 事务回调里再 `query` 会在普通 mutex 上死锁 | **已修** `recursive_mutex`；嵌套 `run_tx` 直接拒绝 |
| 高 | 删章先删版本、后删章，第二步失败会留下没有正文的历史，或反过来 | **已修** 删章、删书各包在一个事务里 |
| 高 | 流式错误文本可能带上 API 密钥 | **已修** 发出前按密钥子串抹掉；密钥不进提示词 |
| 中 | curl 默认可能跟随重定向到内网 | **已修** `FOLLOWLOCATION=0`，协议限制为 https |
| 中 | HTTP 200 但负载是 `error` 时会被当成空回复并提交 | **已修** 视为模型失败，不进入 Committing |
| 中 | 同步回复用 `substr` 切断中文 | **已修** 该接口改为固定说明，不再切片 |
| 低 | 检查连续性失败会把已经写上的章节报成 400 | **已修** 保存成功仍返回章节，连续性可为空 |
| 说明 | 事实矛盾检测 | 理论里明确不做。fact 只单调向前 |
| 说明 | `set_outline` / `update_bible` / `update_voice` / `search_web` | 写模式会计一轮并返回「未实现」，不落库 |
| 待办 | 本环境无 Postgres，版本 SQL 与流式落库没有对真实库跑过 | 有库后再做一次写入回读 |
| 待办 | 单连接；一次流式最长约 120 秒乘三轮，占住一个 worker | 连接池仍待做 |
| 待办 | 邮件验证、设置页写入密钥 | 仍是 P1b |

事务期间持有连接锁，所以回调里禁止再开 `run_tx`。密钥只留在当次请求的栈上，SSE 帧里没有它。

## 设计补充（P1）

- **会话**：opaque token 存库；无库开发模式（`LANGAO_AUTH_ENABLED=false`）才允许 HMAC 信封兜底。
- **密码**：PBKDF2-HMAC-SHA256 10 万次；后续可换 Argon2 而不改 HTTP。
- **隔离**：所有稿库 SQL 带 `user_id`；大纲删除级联子树。
- **双栈**：Node 与 C++ 会话 Cookie 名不同，切流前不要混用同一浏览器会话期望。
