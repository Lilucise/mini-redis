# mini-redis

用 C++ 从零实现的迷你 Redis：网络层、RESP 协议层、命令/存储层、AOF 持久化层，
以及配套的自研压测工具。8 周逐层构建，每层独立提交（v0.1 → v0.9 tag 可回溯）。

## 架构

```
                                  ┌──────────────────────────────┐
   redis-cli ──── TCP ────▶      │  main thread: epoll (ET)     │
                                  │                              │
                                  │  read() -> buffers[fd]       │
                                  │  Agreement (3-state parse)   │
                                  │    Incomplete -> wait        │
                                  │    Error      -> -ERR proto  │
                                  │    OK -> ExecuteCommand      │
                                  │           |                  │
                                  │           v                  │
                                  │  cmd_table_ lookup           │
                                  │  db_ (unordered_map)         │
                                  │  AppendLog -> write (+fsync) │
                                  └──────────────┬───────────────┘
                                                 │ reply string
                                                 v
                                  ┌──────────────────────────────┐
                                  │  ThreadPool (4 workers)      │
                                  │  write() back to client      │
                                  └──────────────────────────────┘
```

## 分层与版本里程碑

| 层 | Tag | 内容 |
|---|---|---|
| v0.1 网络层(阻塞) | — | 4线程阻塞 echo，基线 21.6k QPS |
| v0.2 epoll ET | v0.2 | 非阻塞+事件循环+线程池 |
| v0.3 协议层 | v0.3 | RESP 双格式（数组/inline）、三态解析器、per-connection 缓冲区 |
| v0.4 命令/存储层 | v0.4 | 命令表分发、unordered_map、参数校验，基线 ~17k QPS |
| v0.5-0.7 命令扩展 | v0.7 | keys/exists/append/strlen/flushall、EX 过期（绝对时间戳） |
| v0.8 AOF | v0.8 | 追加日志+fsync+重放恢复+尾部截断处理 |
| v0.9 压测 | v0.9 | fsync 成本实证、everysec 批量落盘 |

## 压测数据（自研 bench_client，4 连接 PING/SET 往返）

| 配置 | QPS | 结论 |
|---|---|---|
| PING 无 AOF | ~17,000 | 协议+命令栈基线 |
| SET + AOF + fsync | ~490 | fsync 是全局串行点（~2ms/次），↓97% |
| SET + AOF 无 fsync | ~13,900 | 写命令本身 ↓18% |
| SET + everysec | — | 每秒批量 fsync，安全换吞吐 |

## 关键设计决策

- **命令执行留主线程**（Redis 同款）：db_ 天然无锁，省并发控制开销；线程池只做 write
- **三态解析器**（OK/Incomplete/Error）：Incomplete 零消费等下次数据，天然抗 TCP 任意切分
- **AOF 记原始字节流**：重放=把文件当 socket 喂同一个解析器，零重复代码
- **过期存绝对时间戳**：跨重启语义自然成立，惰性删除零后台成本
- **everysec**：write 到页缓存（快），fsync 后台每秒批量（安全让价 1 秒）

## 构建

```bash
mkdir build && cd build && cmake .. && make
./mini_redis          # 监听 :9999
redis-cli -p 9999     # 或 ./build/bench_client
```

## 目录

```
include/   mini_redis.h resp.h
src/       mini_redis.cpp resp.cpp bench_client.cpp
main.cpp   启动接线：LoadAof → OpenAof → epoll 初始化
```