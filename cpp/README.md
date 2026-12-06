# 蓝稿 · C/C++ 运行时（重写中）

本目录是以 C/C++ 为底座的全栈重写工程。产品分析与迁移分期见 [`../docs/CPP_REWRITE.md`](../docs/CPP_REWRITE.md)。

## 依赖

- CMake ≥ 3.20，C++20 编译器
- OpenSSL、libcurl、libpq、nlohmann_json

Ubuntu 示例：

```bash
sudo apt-get install -y build-essential cmake libssl-dev libcurl4-openssl-dev libpq-dev nlohmann-json3-dev
```

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## 运行

```bash
# 无数据库也可起 P0 壳（健康检查 + 静态页）
LANGAO_AUTH_ENABLED=false ./build/langao_server

# 有 Postgres 时
export DATABASE_URL=postgres://USER:PASSWORD@127.0.0.1:5432/langao
export KEY_ENCRYPTION_SECRET='至少三十二个字符的随机串________'
export LANGAO_AUTH_SECRET='至少三十二个字符的随机串________'
./build/langao_server
```

打开 `http://127.0.0.1:8080/`，`GET /health` 与 `GET /api/v1/meta`。

## 阶段

| 阶段 | 状态 |
| --- | --- |
| P0 骨架 | 完成 |
| P1 鉴权 + 稿库 CRUD | 进行中（核心 REST 已通） |
| P2 Agent 工具循环 | 待做 |
| P3 书桌 UI 对齐 | 待做 |
| P4 切流 | 待做 |

修改日志：[`../docs/CHANGELOG_CPP.md`](../docs/CHANGELOG_CPP.md)

现有 Node/TS 应用保留在仓库根目录，作为行为对照，不会在本阶段删除。
