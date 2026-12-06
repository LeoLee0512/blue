# 蓝稿 · C/C++ 全栈重写基线

> 分析日：2026-03-07（Asia/Shanghai）  
> 分支：`cursor/cpp-fullstack-rewrite-93de`  
> 新代码根：`cpp/`  
> 现有 Node/TS 代码保留作行为对照，本阶段不删除。

## 1. 产品是什么

**蓝稿**是面向中国大陆成年用户的免费 AI 小说写作台：用户自带大模型 API Key（BYOK），软件本身免费。核心价值是把大纲、章节、人物、「手里的线」、文风档案写入持久稿库，而不是只在聊天窗口贴不会保存的长文。

| 维度 | 现状 |
| --- | --- |
| 品牌 | 蓝稿（site title） |
| 许可 | MIT |
| 商业模式 | FREE_FOR_ALL；schema 里有钱包/套餐但当前强制免费 |
| 合规 | 18+ 注册确认；关于页备案表；简体中文 |

## 2. 现状架构摘要

```
浏览器 React 书桌
    │  TanStack Start server functions
    ▼
authMiddleware → novel/api.ts → store / engine
    │
 Neon Postgres（或本地 PGLite）
```

- **前端**：Vite 8 + React 19 + TanStack Router；窗格在 SPA 状态里切换（library / studio / outline / manuscript / poetry / notes / skills / plugins / connect / stats / agent）。
- **后端**：无独立 REST；`createServerFn` + Better Auth `/api/auth/*`。
- **核心代码量**：约 1.9 万行；最重文件 `engine.server.ts`、`store.server.ts`、`panes.tsx`。
- **不迁移脚手架**：Grok connectors、WebRTC multipayer、PWA 安装页。

## 3. 目标栈（C/C++ 底座）

| 层 | 选型 | 说明 |
| --- | --- | --- |
| 语言 | C++20 | 业务与服务一体 |
| 构建 | CMake 3.20+ | `cpp/CMakeLists.txt` |
| HTTP | cpp-httplib | 单进程 REST + 静态资源 |
| JSON | nlohmann/json | 请求/响应与 transcript |
| TLS/HTTP 出站 | libcurl + OpenSSL | 调用户模型；密钥箱 |
| 数据库 | libpq → PostgreSQL | 兼容现有 schema |
| 前端 | `cpp/web/` 静态壳 | 由 C++ 托管；后续可换渲染层 |
| 鉴权 | 自研 session Cookie | 等价邮箱密码能力，不依赖 Better Auth |

## 4. 必须保留的业务契约

### 4.1 Agent

- 人格：`STABLE_SYSTEM`（自称蓝稿；短句；无营销腔；工具落库）。
- 工具名与副作用：`update_bible` / `set_outline` / `write_chapter` / `save_character` / `update_voice` / `update_ledger` / `search_web`。
- 最多 3 轮工具；`talk` 意图禁止写库工具（搜索除外）。
- `write_chapter`：同名覆盖；`fact` 一旦写入不可改；`so_far` 120–220 字覆盖进度；同步大纲 `status=written`。
- `update_ledger`：三段标题「作者知道 / 未收的线 / 人物此刻」。

### 4.2 安全

- 模型地址：仅 HTTPS；主机/路径/模型**逐字**白名单；禁止私网、禁止跟随重定向、禁止 URL 内账号。
- API Key：AES-256-GCM `enc:v2`，AAD=`langao-user:{id}`；保留 v1 只读解密梯子。
- 错误面：客户端错误白名单（不回传上游原文密钥/堆栈）。
- 数据隔离：每条查询带 `user_id`；注销确认文案 `注销账号`；级联清理。

### 4.3 产品能力清单（须分期回迁）

1. 邮箱注册/登录/验证/重置 + 18+  
2. 作品库 CRUD；一句起稿  
3. 三幕大纲模板 + 手改大纲  
4. 章节正文；人物表  
5. BYOK 白名单连接（8 家约 41 模型）  
6. 技能 / 插件 / 工作室旋钮（wild / thinking / web）  
7. Agent 工具循环  
8. 文风档案 + 从文本学习（正文不入库，只留标题）  
9. 连续性：`so_far`、`fact`、手里的线、评书  
10. 诗与笔记 + AI 续写  
11. 用量日历；Markdown 导出；账号注销  

休眠：墨点钱包、社区分享读取、联网搜索开关（实现保留、默认关）。C++ 侧已另开座位价目（一杯 / 长夜），见 `docs/CPP_THEORY.md` 第 7 节。Node 书桌仍是全免费。

## 5. 目录约定

```
cpp/
  CMakeLists.txt
  include/langao/     # 公共头
  src/                # 实现 + main
  sql/                # 合并 schema
  web/                # 静态书桌壳
  third_party/        # httplib.h
  tests/              # 白名单 / 密钥箱单测
docs/CPP_REWRITE.md   # 本文
```

现有 `src/`、`migrations/`、`server/` **保持不动**，作为对照实现与回归预言机。

## 6. 迁移分期

| 阶段 | 目标 | 验收 |
| --- | --- | --- |
| **P0** | 可编译骨架、类型、白名单、密钥箱、合并 SQL、HTTP `/health`、静态首页 | 已完成 |
| **P1** | Auth + 稿库 CRUD REST（注册登录会话、小说/大纲/章节/人物） | 核心路由已落地 |
| **P2** | 版本链、写前检查、流式 Agent（三轮、提交时落库） | 写作环已落地；ping / learn / review / seed 仍待做 |
| **P3** | 书桌 11 窗格 UI 对齐 | 建书→大纲→写章→导出冒烟 |
| **P4** | 切流；TS 只读或下线 | 生产 BYOK 只走 C++ |

形式模型见 [`CPP_THEORY.md`](CPP_THEORY.md)。开发修改日志见 [`CHANGELOG_CPP.md`](CHANGELOG_CPP.md)；自查见 [`CPP_SELF_AUDIT.md`](CPP_SELF_AUDIT.md)。

## 7. API 面（目标 REST，与 server fn 一一对应）

前缀：`/api/v1`，除登录注册外均需 session。

| Method | Path | 对标 |
| --- | --- | --- |
| GET | `/health` | 存活 |
| GET | `/api/v1/bootstrap` | `bootstrap` |
| POST | `/api/v1/novels` | `createNovel` |
| GET | `/api/v1/novels/:id` | `loadNovel` |
| PATCH | `/api/v1/novels/:id` | `updateNovel` |
| DELETE | `/api/v1/novels/:id` | `removeNovel` |
| POST | `/api/v1/novels/:id/agent` | 同步入口，不落稿 |
| POST | `/api/v1/novels/:id/agent/stream` | 流式 Agent |
| GET | `/api/v1/novels/:id/chapters/:chapterId/versions` | 版本链 |
| POST | `/api/v1/novels/:id/chapters/:chapterId/restore` | 向前再写一版 |
| POST | `/api/v1/novels/:id/continuity` | 写前检查 |
| POST | `/api/v1/connection/ping` | `pingModel` |
| … | （其余见 `cpp/include/langao/api_routes.hpp`） | |

## 8. 风险

- Better Auth → 自研 session：须重新设计邮件验证与速率限制，行为对齐优先于库复用。
- PGLite 开发路径不再默认；本地需 Postgres（或后续加 SQLite 开发档）。
- Agent 超时 120s、三轮工具：C++ 侧须显式超时与取消。
- 白名单模型列表会变：继续单一数据源（`whitelist.cpp`），前后端共用生成物或同源头。

## 9. 本 PR 明确不做

- 不删除 Node 应用  
- 不完整移植 React 书桌  
- 不启用社区架与计费  
- 不迁移 Grok / WebRTC 脚手架  
