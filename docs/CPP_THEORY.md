# 蓝稿 C++ · 形式模型

实现前的约定。代码里的 `langao/graph.hpp` 只允许实现本文的对象和转移，不另起一套规则。

记号：ε 是空串，⊥ 表示没有父节点。图的边都是有向边。

## 1. 大纲树

顶点是大纲节点。边 `子 → 父`（父指针）。

**定义（树）。** 边集是一棵树（或森林）当且仅当：

1. 每个节点至多一条出边（一个父节点）。
2. 沿父指针行走必然到达 ⊥，且途中不重复顶点（无环）。

**判定。** 从每个顶点沿父指针走，用灰/黑染色：走到灰点即环。复杂度 O(|V|)。

**改父。** 把节点 `n` 的父改成 `p` 合法，当且仅当从 `p` 沿现有父指针走不到 `n`（含 `p = n`）。否则拒绝。

**删除。** 删 `n` 时删除后代闭包：沿「父 → 子」反向边做 DFS。闭包外的边不变。

三幕模板按父在前、子在后插入，因此构造出来的图满足定义。

## 2. 章节版本链（持久链表）

一部书的每一章对应一条链。节点

```
Version = (id, parent ∈ Id ∪ {⊥}, title, body, fact)
```

父指针构成一条以 ⊥ 结尾的路径。旧节点一旦写入就不再修改（持久）。

**事实单调。** 若某节点 `fact ≠ ε`，则它的一切更晚版本（沿子方向，也就是 parent 指向它的节点）的 `fact` 与它相同。

**提交 `commit(head, body, fact)`。**

- 若 `head.fact ≠ ε`，新节点的 fact 取 `head.fact`，丢弃传入值。
- 否则取传入的 fact（可为空）。
- 新节点的 parent 是 head。旧节点不变。
- 若 body 与 fact 都与 head 相同，不新建节点（链不变）。

**回退 `restore(head, target)`。**

- `target` 必须是从 head 沿 parent 能走到的祖先。
- 不删除 target。新建节点：body 抄 target，fact 服从事实单调（以 head 为准），parent 是 head。
- 因此回退是向前再写一版，历史仍可走到旧正文。

## 3. 连续性图

只读图，写章之前求一次。

- 人物顶点：名册里的姓名，长度 2 到 4 个码点。
- 线：账本「未收的线」里每一条 `- 物件｜埋在哪｜打算在哪收回`。物件是顶点，长度为 2 到 12。
- 章是一条路径 `c0 → c1 → … → c_{n-1}`。拟写正文当作虚拟末章 `c_n`。

**近名。** 在连续汉字串上取与姓名等长的片段 `g`。`g` 命中当且仅当：与姓名恰好差一个码点，且两个不同的码点都不在常用字集里，且 `g` 不是另一个已登记姓名。这是汉明距离 1，并排除常用字替换。

**断线。** 对每条线的物件，设它最后一次出现的章下标为 `last`（标题或正文包含该物件）。若 `last ≥ 0` 且 `(n - 1 - last) > 2`，记一条断线。只报告间隔最大的那一条。`n` 含虚拟末章时，用含拟写正文之后的序列。

**输出。** 零条或若干条 `{kind, detail}`，`kind ∈ {drifted_name, stale_thread}`。每个姓名至多一条近名，全部收集完再算断线；断线只留间隔最大的一条。近名不吞掉断线。检查不改图、不落库。

没有可靠的蕴含判定，所以本文不把「这句话与 fact 矛盾」写成自动定理。fact 只受第 2 节的单调约束。

## 4. Agent 自动机

状态

```
Idle → Packed → Streaming → ToolGate → Streaming → … → Committing → Done
                 ↘ Failed ↗
```

| 信号 | 前提 | 后继 |
| --- | --- | --- |
| Pack | Idle | Packed |
| OpenStream | Packed | Streaming |
| Token | Streaming | Streaming |
| NeedTool | Streaming 且轮数 < 3，且不是「只聊却要改稿」 | ToolGate，轮数 +1 |
| NeedTool | 轮数已经是 3 | Failed |
| NeedTool | 只聊且工具会改稿 | Streaming（轮数不变，工具丢弃） |
| ToolDone | ToolGate | Streaming |
| Stop | Streaming | Committing |
| CommitOk | Committing | Done |
| CommitErr 或 Fail | 除 Done 外 | Failed |
| 其它 |  | Failed |

轮数上限 3，与现有 Node 循环一致。落库只发生在 Committing，并且是数据库里的一个事务：版本链、进度、账本、人物要么一起提交，要么全部回滚。不在 Token 信号上写库。

写模式下，尚未实现的工具仍然进入 ToolGate 并消耗一轮，结果是「未实现」，不产生暂存写入。只聊模式丢弃一切会改稿的工具（`write_chapter`、`set_outline`、`update_bible`、`save_character`、`update_voice`、`update_ledger`），轮数不变。

流式帧是这个自动机的可观察轨迹：`data: {"state","kind","text"?}`，以空行分隔。

## 5. 构建生命周期

编译单元依赖图：若文件 A 含 `#include "langao/X.hpp"`，则有边 `A → X.hpp`（A 依赖 X）。

**定理（可编译）。** 该图无环时，Kahn 算法给出拓扑序；按该序编译接口，再链接。有环则构建失败。测试 `include_graph` 在每次构建时检查这件事。

生命周期状态：

```
Clean → Configured → Compiling → Linked → Tested
                         ↘ Failed
```

`Compiling` 的内部游标是拓扑序上的下标。`link` 只在游标走完所有翻译单元后合法。

| 信号 | 前提 | 后继 |
| --- | --- | --- |
| Configure(n) | Clean，n ≥ 0 | Configured，单元数 = n，游标 = 0 |
| StartCompile | Configured | Compiling |
| UnitDone | Compiling 且游标 < 单元数 | Compiling，游标 +1 |
| Link | Compiling 且游标 = 单元数 | Linked |
| Test | Linked | Tested |
| Fail | Compiling | Failed |
| 其它 |  | Failed |

## 6. 不变量一览

| 名称 | 陈述 |
| --- | --- |
| Tree | 大纲父指针无环 |
| Persist | 版本节点不原地改 body |
| FactMonotone | 非空 fact 向后不变 |
| RestoreAppend | 回退只追加节点 |
| ToolBound | NeedTool 成功次数 ≤ 3 |
| CommitAfterText | 写库只在 Committing |
| AcyclicBuild | `langao/` 头文件依赖无环 |
| SeatOrder | 座位秩 free < cup < night；购买不降低秩 |
| PayOnce | 订单 Open 结账恰好延长一次；Granted 再结账不延长；Void 不能结账 |
| Fen | 金额是正整数分，不使用浮点 |

## 7. 座位与订单

墨点钱包和社区架不在这套模型里。收入是座位时长。推理费由用户自己的密钥支付，座位卖的是稿位和能力。

秩 `free = 0 < cup = 1 < night = 2`。

**有效座位。** 存储的座位是 cup 或 night，且 `until > now` 时，有效座位就是它。否则有效座位是 free。`until` 缺失或已到，一律按 free，不因为脏数据变成永久付费。

**授予 `grant(current, sku, now)`。**

- `current` 必须已经是有效座位。
- `base = max(current.until, now)`。free 的 until 视为 0，所以 base 取 now。
- 新秩 = max(当前秩, 商品秩)。一杯不会把长夜降级。
- 新 until = base + 30 × 86400 秒。一个月在这里定义为 30 个整天，避免日历月的时区误差。

**价目（分）。** 一杯 1800，长夜 6800。订单记下开单时的金额。结账使用订单上的金额，不回读后来的价目。

**订单状态。**

```
Open → Granted
Open → Void
```

Granted 与 Void 是终态。结账信号：

| 当前 | 效果 |
| --- | --- |
| Open | 授予一次，变为 Granted |
| Granted | 重放：返回当前座位，不改 until |
| Void 或其它 | 拒绝 |

同一用户至多一张 Open 单（部分唯一索引）。结账与授予在同一个数据库事务里，用行锁挡住并发的第二次结账。

结账口令不在会话里。口令缺失、过短或不匹配时，结账拒绝，座位不变。
