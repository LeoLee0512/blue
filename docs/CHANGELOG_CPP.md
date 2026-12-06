# 蓝稿 C/C++ 重写 · 开发修改日志

时区：Asia/Shanghai。只记录 `cpp/` 与重写文档相关变更。

形式约定在 [`CPP_THEORY.md`](CPP_THEORY.md)。下面的图和那份约定是同一套对象。

## 2026-12-07 · 座位价目（一杯 / 长夜）

推理费仍由作者自己的密钥支付。蓝稿卖的是座位时长，不恢复墨点，也不重开社区架。

价目写死为整数分：一杯 1800（¥18.00 / 30 天），长夜 6800（¥68.00 / 30 天）。三十天按 30×86400 秒计。习作免费，同时只能有一本。

- `GET /api/v1/billing/offers` 公开价目
- `POST /api/v1/billing/orders` 开一张未结的单，记下当时的金额
- `POST /api/v1/billing/orders/:id/confirm` 只认 `X-Langao-Billing`。口令缺失、短于 16 字节或不匹配时拒绝，座位不变
- 结账与授予在同一事务里。同一张单再结一次不延长时间。作废的单不能结账
- 买一杯不会把长夜降成一杯，只把现有到期日往后推
- `plan_until` 缺失或已到，一律按习作，不会因为脏数据变成永久付费
- 首页展示价目，并写明浏览器不能把自己标成已付款

```mermaid
stateDiagram-v2
  [*] --> Open
  Open --> Granted: 口令正确且尚未授予
  Open --> Void: 购票人作废
  Granted --> Granted: 再次结账，until 不变
```

```mermaid
graph LR
  free["习作 · 1 本"] --> cup["一杯 · 不限本"]
  cup --> night["长夜 · 含把旧作交给蓝稿"]
```

箭头是购买可以走到的方向。已经在长夜时再买一杯，秩留在长夜，时间延长。

Node 书桌仍按全免费运行。收费从 C++ 服务开始，避免把还在线上的旧书桌突然锁上。

## 2026-12-07 · 版本链、写前检查、流式提交

## 2026-12-07 · 版本链、写前检查、流式提交

约定先写进 `docs/CPP_THEORY.md`，再落到 `langao/graph.hpp`。稿库和 HTTP 只调用这些函数，不另写一套判定。

### 改了什么

- 章节版本表 `chapter_versions`（`seq` 单调）。保存章节时先按持久链表提交：正文和事实都没变就不新增节点；事实一旦非空，后面的版本沿用它。回退是再追加一个节点，旧节点不动。
- 大纲改父之前用父指针走一遍，走到自己就拒绝。删除仍然拿后代闭包。
- `POST /api/v1/novels/:id/continuity` 与保存章节的响应都返回近名和断线。检查不落库，也不判断「这句话和事实矛盾」。
- `POST /api/v1/novels/:id/agent/stream` 按自动机推 SSE。Token 在 Streaming 发出。工具先暂存，只在 Committing 用一个事务写入章节版本、进度、账本、人物。失败则整单回滚。不跟随重定向，只允许 https。错误文本里若出现密钥会被抹掉。
- 同步 `POST .../agent` 明确不落稿。
- 启动时按文件名顺序执行 `cpp/sql/*.sql`。
- 构建依赖图由 `include_graph` 测试检查无环。生命周期自动机：没编完单元就 Link，进入 Failed。

### 版本链

```mermaid
graph LR
  v4["v4 回退 · body 抄甲 · fact 仍是事实一"] --> v3["v3 丙 · fact 事实一"]
  v3 --> v2["v2 乙 · fact 事实一"]
  v2 --> v1["v1 甲 · fact 空"]
```

箭头是 parent 指针。v1 到 v3 是三次提交。v4 的 parent 是 v3，body 抄 v1。历史还能走到甲。

### 大纲树

边是子 → 父。改父合法当且仅当从新父走不到自己。

```mermaid
graph BT
  b1["节拍"] --> c1["章"]
  c1 --> v1["卷"]
  v1 --> root["⊥"]
```

把卷的父改成节拍会闭合环，请求被拒绝。删「章」时，节拍和章一起离开，卷留下。

### 连续性

人物名和「未收的线」里的物件是顶点。章是一条路径，拟写正文是虚拟末章。近名是汉明距离 1，并且两个不同的字都不在常用字里。断线是物件最后一次出现之后隔了超过两章，只留间隔最大的一条。两种都报告。

```mermaid
graph LR
  c0["日常 · 林挽 / 铜钥匙"] --> c1["裂口"]
  c1 --> c2["深入"]
  c2 --> c3["代价"]
  name["人物 林晚"] -.-> c0
  key["物件 铜钥匙"] -.-> c0
```

### Agent 自动机

```mermaid
stateDiagram-v2
  [*] --> Idle
  Idle --> Packed: Pack
  Packed --> Streaming: OpenStream
  Streaming --> Streaming: Token
  Streaming --> ToolGate: NeedTool 且轮数小于 3
  Streaming --> Streaming: 只聊且工具会改稿
  ToolGate --> Streaming: ToolDone
  Streaming --> Failed: 第 4 次 NeedTool
  Streaming --> Committing: Stop
  Committing --> Done: CommitOk
  Committing --> Failed: CommitErr
  Packed --> Failed: Fail
  Streaming --> Failed: Fail
```

落库只画在 Committing。Token 不写库。

### 构建依赖与生命周期

`#include "langao/X.hpp"` 是一条依赖边。无环才有拓扑序。

```mermaid
graph TD
  http["http_server.cpp"] --> stream["agent_stream.hpp"]
  stream --> store["store.hpp"]
  stream --> engine["engine.hpp"]
  store --> graph["graph.hpp"]
  store --> types["types.hpp"]
  engine --> types
```

```mermaid
stateDiagram-v2
  [*] --> Clean
  Clean --> Configured: Configure
  Configured --> Compiling: StartCompile
  Compiling --> Compiling: UnitDone
  Compiling --> Linked: Link 且游标走完
  Compiling --> Failed: Link 过早或 Fail
  Linked --> Tested: Test
```

### 验证

```bash
cd cpp && cmake -S . -B build && cmake --build build -j && ctest --test-dir build --output-on-failure
```

`graph` 覆盖环、事实单调、回退追加、近名与断线同时出现、第四轮工具失败、只聊丢弃改稿、没编完就链接失败。`include_graph` 覆盖当前源码的头文件依赖无环。本环境没有 Postgres，版本表的 SQL 没有对真实库跑过。

## 2026-03-07 · 写入失败不再伪装成「找不到」

- `query` 同时接受 `COMMAND_OK`（无 RETURNING 的 UPDATE）与 `TUPLES_OK`；失败记 `last_ok=false`
- 稿库写入失败抛「没有写入」，与「没有这部作品」分开
- 注册改为单条 CTE，邮箱冲突不会留下没有密码的用户；会话插入失败不再发空登录
- 登录找不到账号时仍跑一次密码校验，避免用耗时区分账号是否存在
- JSON 的 `id` / `parentId` / `nodeId` 不是字符串时返回「字段类型不对」，不再抛未捕获异常
- 显示名按码点截到 80

## 2026-03-07 · P1 鉴权 / 稿库 CRUD + 自查修复

### 新增

- `POST /api/v1/auth/register|login|logout`，`GET /api/v1/auth/me`
  - 密码：`pbkdf2_sha256$100000$salt$hash`（OpenSSL）
  - 会话：写入 Postgres `session` 表；`Set-Cookie: langao_session=…; HttpOnly; SameSite=Lax`
  - 注册强制 `adultConfirmed=true`（文案对齐 Node）
- 稿库 REST：`PATCH/DELETE /novels/:id`，大纲/三幕模板，章节，人物 CRUD
- `include/langao/api_routes.hpp`：冻结 P1 路由表
- `docs/CPP_SELF_AUDIT.md`：自查清单与结论
- 单测：`auth_cookie`（精确 Cookie 解析 + 密码哈希）

### 修复（自查 / 承接 Codex）

- Cookie 改为按 `;` 切分后**精确匹配**名称，避免 `evil_langao_session` 劫持
- `ensure_account` 先查 `"user"`，缺失抛 `ACCOUNT_GONE`（防注销后重建档案）
- bootstrap / detail JSON 补回 `sources`、`usage`、`messages`
- 字段截断改为 Node 语义：`clip_text`（去 NUL、trim、按 Unicode 码点）；标题上限 80
- 静态资源拒绝 symlink；空文件与打开失败区分
- `RAND_bytes` 失败 fail-closed；HMAC 比较改 `CRYPTO_memcmp`
- auth 开启但无 DB：启动失败；生产环境拒绝弱密钥 / 缺库
- httplib worker 池限制为 4，减轻单连接互斥争用

### 刻意对齐 / 暂缓

- **不**强制「免费档只能一本」：Node 现为 `FREE_FOR_ALL`（plan=`night`）
- 邮件验证 / 重置密码、settings 密钥箱写入、Agent 三轮工具：仍属后续切片
- Cookie 名 `langao_session` 与 Node `__Host-grok-auth.session_token` 不同（原生栈独立会话）

### 验证

```bash
cd cpp && cmake -S . -B build && cmake --build build -j && ctest --test-dir build --output-on-failure
LANGAO_AUTH_ENABLED=false ./build/langao_server   # 无库烟测
```

## 2026-03-07 · P0 骨架 + Codex 跟进

- 初建 `cpp/`：白名单、目录、密钥箱、合并 schema、HTTP 壳
- Codex：PG 互斥、asset path jail、密钥箱 base64url 冒号格式、UTF-8 字节边界裁剪
