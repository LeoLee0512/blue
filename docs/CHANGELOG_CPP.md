# 蓝稿 C/C++ 重写 · 开发修改日志

时区：Asia/Shanghai。只记录 `cpp/` 与重写文档相关变更。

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
