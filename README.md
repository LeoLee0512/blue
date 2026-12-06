# 蓝稿

免费的中文 AI 小说写作台：用户自带模型 API Key，软件本身免费。

## 两条运行时

| 路径 | 说明 |
| --- | --- |
| 根目录（Node / TypeScript） | 当前线上对照实现（TanStack Start + Better Auth + Postgres） |
| [`cpp/`](cpp/) | **C/C++ 全栈重写**（进行中）。分析见 [`docs/CPP_REWRITE.md`](docs/CPP_REWRITE.md) |

## Node 开发（对照实现）

```bash
cp .env.example .env
npm install
npm run dev
```

## C++ 重写（新底座）

```bash
cd cpp
cmake -S . -B build
cmake --build build -j
LANGAO_AUTH_ENABLED=false ./build/langao_server
```

详见 [`cpp/README.md`](cpp/README.md)。
