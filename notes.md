## 2026-11-12 · CMake 骨架

- 为什么用 CMake：多文件项目的构建自动化，手敲 g++ 命令不可维护
- 关键三行：CXX_STANDARD 17 / REQUIRED ON / add_executable
- 踩的坑：cmake -B -build 打错，-B 后面跟的是目录名参数不是选项
- 为什么 build/ 要 gitignore：它随时可以删掉重新生成，不属于源码
- 下一步：epoll echo server，阻塞版 → epoll LT → ET

## 2026-11-12 · Echo Server 阻塞版

- read 返回值三种情况：>0 字节 / =0 对端关闭 / <0 出错
- 踩的坑：setsocket 拼错、没重新编译跑的旧程序、telnet 退出是 quit 不是 exit
- 看到的现象：第二个连接卡住，断开第一个它才活——阻塞的本质是 read 把线程焊死在一个连接上
- 调试手段：关键路径加打印 + ss -tlnp 确认监听
- 终端基础操作：编译代码：cmake --build build，运行程序：./build/echo_server，启动telnet并访问：telnet 127.0.0.1 9999，退出telnet：quit

## 2026-11-14 · LT Epoll Echo Server

- 注册进入epoll里的文件必须设置非阻塞，使用按位或的方式设置标志位
- 在listen后创建epoll
- 给epoll注册/删除文件，使用epoll_ctl(epoll, op, fd, event); // epoll文件、操作、需要注册的文件、注册的事件。其中EPOLL_CTL_ADD是注册，EPOLL_CLT_DEL是删除
- epoll_event events[MAX_EVENTS] 是一个event数组，用作收件箱。当epoll_wait时，传入了events的首地址，内核向events里写入就绪的fd
- 获取epoll里就绪fd，使用epoll_wait(epoll_fd, events, max_event, timeout)->ready_events_num // to get ready fd; epoll文件、event数组首地址、event数组的容量、timeout ->就绪fd数
- 就绪的fd包括：1个listen_fd和n-1个accepted_fd
- 当epoll里的fd不需要使用后，先把fd从epoll注销，再关闭fd

## 2026-11-16 · ET Epoll Echo Server

- ET版本和LT版本的最大区别在于，ET版本的数据只在0->1时发出通知，产生事件，并被epoll_wait接收。所以程序每次都必须把一个event的数据读干净。
- 需要注册进epoll的event都加上EPOLLET参数(包括listen_fd和conn)：ev.events = EPOLLIN | EPOLLET;
- 调整listen_fd读取accept队列、conn读取字节流、conn写入字节流的方式，从单次读取改为循环读取直到读完

## 2026-11-16 · 客户端与EchoServerET交互全流程

### O0 Server启动

```
   Server 进程                    内核
─────────────────────────────────────────────
socket() ──────────────────────→ 分配 listen_fd
bind(:9999) ───────────────────→ 端口表登记 9999
listen(fd,128) ────────────────→ 标记为监听态，开accept队列
epoll_create1() ───────────────→ 建红黑树(注册表)+就绪链表
epoll_ctl(ADD listen_fd, EPOLLIN|EPOLLET)
        [登记卡: listen_fd, 关心可读] ─→ 放进红黑树
epoll_wait(...) ───────────────→ 就绪链表是空的 → 进程睡眠 💤
```

### O1 三次握手建立连接

```
   Client                          内核（协议栈）
─────────────────────────────────────────────
connect(127.0.0.1:9999) ──→ ① SYN ──────→ 回 SYN+ACK，把它排进
                                          listen_fd 的半/全连接队列
        ←────────── ② SYN+ACK
        ──→ ③ ACK ──────→  握手完成！连接进入 accept 队列
                           ⚡事件诞生：listen_fd 可读
                           把 listen_fd 挂上【就绪链表】
```

### O2 Server accept

```
   Server                          内核
─────────────────────────────────────────────
epoll_wait 返回，n=1
events[0] = { EPOLLIN, fd=listen_fd }
   ↓ data.fd == listen_fd → 是新连接事件！

accept 循环（ET 铁律）：
  accept() ─────────────────────→ 从 accept 队列取出连接
                                 ← 返回 conn_fd（socket 就在
                                    你和内核之间的第三个角色：conn_fd
                                    两端各一份，内核里是同一连接的两张脸）
  set_nonblocking(conn_fd) ─────→ 标志位拨上 O_NONBLOCK
  epoll_ctl(ADD conn_fd, EPOLLIN|EPOLLET)
        [登记卡: conn_fd, 关心可读, 边沿触发] ─→ 放进红黑树
  accept() 再调一次 ────────────→ 队列空了 → -1, errno=EAGAIN
  break，回到 epoll_wait ────────→ 无事 → 继续睡 💤
```

### O3 客户端发送数据

```
   Client                          内核                          Server
──────────────────────────────────────────────────────────────────
send("hello\n")
  ──→ 分段经网络到达
      网卡 → 协议栈
      数据写入 conn_fd
      的接收缓冲区 📦
                    ⚡ 数据从无到有 = 一个"边缘"！
                    ⚡ET 事件诞生：conn_fd 可读
                    挂上就绪链表
                    唤醒 sleeping 进程 ──→ epoll_wait 返回 n=1
                                           events[0]={EPOLLIN, conn_fd}

                                           ↓ 不是 listen_fd → 读事件

                                           read 循环（ET 铁律）：
                                           read(conn_fd, buf, 1024)
                                           ← 内核从缓冲区搬出 6 字节
                                           write(conn_fd, buf, 6)
                                           ──→ 写入发送缓冲区
                                               ──→ 协议栈 → 网卡
      ←────────────────────── "hello\n" 飞回客户端
      recv → 屏幕显示 hello ✅

                                           read() 再调一次
                                           ← 缓冲区已空 → -1, EAGAIN
                                           （"榨干了"的正常出口）
                                           break → epoll_wait
                                           ──→ 无事 → 继续睡 💤
```

### O4 客户端断开

```
   Client                          内核                          Server
──────────────────────────────────────────────────────────────────
Ctrl+] → quit
  ──→ 发 FIN
      内核：conn_fd 收到 FIN
      ⚡读事件（读到的将是 EOF）
      挂就绪链表，唤醒 server ──→ epoll_wait 返回
                                           read(conn_fd,...)
                                           ← 返回 0 ← 对端关闭的铁证
                                           epoll_ctl(DEL conn_fd)
                                           ──→ 从红黑树抽掉登记卡
                                           close(conn_fd) ──→ 释放
                                           回 epoll_wait 💤
```

## 2026-11-23 · 线程池类

- thread 线程、mutex 互斥锁、condition_variable 条件变量、functional 函数
- mutex是一个互斥锁，用unique_lock和lock_guard申请开锁工牌
- function<void()>是指代任意可调用的函数的类型
- condition_variable是控制多变量的对象

## 2026-11-23 · 线程池破坏性实验
### 实验A：使用cv_.wait(lock)，省略等待条件
- 预期结果：输出混乱，结果挂起
- 实验截图：![混乱输出截图](docs/exp/ExpA.png)
- 实验结果：输出混乱，出现“task task 6 done”，
- 实验原理：两个 worker 同时在往 cout 写，输出咬在一起了。这就是去掉条件检查后的连锁反应：某次虚假唤醒（或条件本不成立的唤醒）后，worker 没查条件直接去取 tasks_.front()——从空队列取 front 是未定义行为，取出的“任务”是垃圾，同时锁的节奏也乱了，连 cout 都开始打架。

### 实验B：执行任务前不解锁
- 预期结果：结果有序输出
- 实验截图：![串行输出截图](docs/exp/ExpB.png)
- 实验结果：结果有序输出
- 实验原理：第一个拿到锁的 worker 干活期间，其他 worker 全被挡在锁外；4 个线程退化成 1 个。如果任务里再 enqueue 任务，直接死锁

### 实验C：enqueue后不唤醒
- 预期结果：程序挂死，一条输出都没有（或偶尔有一条后卡住）
- 实验截图：![串行输出截图](docs/exp/ExpC.png)
- 实验结果：结果有序输出
- 实验原理：worker 睡在 wait 里，永远等不到叫醒；析构的 notify_all 也没用——那个广播叫醒的是“睡着的”，而 worker 从没收到过“有活”的信号
- 结果分析：
- 时序运气：main 一口气 enqueue 8 个任务的速度，比 worker 睡着快。worker 进入 wait 时先查 pred——队列里已经有货了，pred 为真，根本没睡，直接取活干。notify 只对“已经睡着的人”有意义，没睡就丢不了
- 析构的兜底：少数情况下某个 worker 真睡了（队列恰好空过一瞬间），后来的任务没 notify 它就丢了通知。但你跑 main 结束时析构函数 notify_all 广播 + 你的退出策略是「stop_ && empty() 才 break」——睡着的 worker 被析构叫醒，发现队列里还有存货，把活干完才走。所以程序照常出全 8 条、正常退出

### 2026-11-24 · 线程池合并到EchoServer里

- 把ThreadPool变为header-only组件，新建一个thread_pool.h文件，将类及类实现写进入，并加上include guard #ifndef #define #endif
- 把write交给线程池

## 2026-11-25 · 复盘线程池合并与测试
- 测试数据
指标	      值
工具	      自研 bench_client（4 线程×4 连接，阻塞 IO，同步往返，6 字节 echo）
QPS	      21,600（稳态）
环境日期	   2026-11-25，WSL2，4 worker
口径	      回显往返，非 RESP 语义；W7 同工具对比

## 2026-11-26 · 复盘涉及知识点
### A. epoll 体系

- **epoll 三调用**：`epoll_create1(0)` 建实例（内核红黑树=登记正本+就绪链表）；`epoll_ctl(ADD/DEL)` 增删登记卡；`epoll_wait` 取就绪列表（events[] 是内核填的收件箱/出参，`data.fd` 是内核带回的备注）。
- **vs select/poll**：后者每次调用把全部 fd 拷进内核+线性扫描 O(n)；epoll 登记一次常驻，返回的只有就绪的，O(活跃数)。
- **LT vs ET**：LT=水平触发，数据没读完每次 wait 都重复通知；ET=边缘触发，只在状态跳变时通知一次（类比硬件中断的上升沿）。ET 性能优势的来源是"不用重复付重复事件的账单"，代价是"读干净"的责任从内核转给用户——必须**循环 read 到 EAGAIN**。TCP 是字节流，无需知道总量，EAGAIN 就是"没得读"的信号。实测 3KB 分包：1024+830+第三次 EAGAIN。
- **非阻塞是 epoll 的前提**：epoll 通知不保证事件仍有效（accept 竞态客户端断开、read 卡死循环）。
- **三循环归属**：accept 循环/read 循环/主循环，各对应不同 EAGAIN 出口。

### B. C 库与 socket

- **socket** = 通信端点的句柄，五元组 {协议, 本地IP:端口, 远端IP:端口}；内核靠五元组区分同端口上的不同连接。"套"=两端 socket 通过 TCP 对应成套。
- **sockaddr_in**：{sin_family=AF_INET, sin_port(网络序), sin_addr(网络序), sin_zero[8]}，共 16 字节。bind/connect 收通用 `sockaddr*` 是 C 时代的**手动多态/类型擦除**：传专用结构、强转通用指针，内核按 family 分派。
- **头文件分工**：`<sys/socket.h>`=行为层（socket/bind/listen/accept/connect/send/recv/setsockopt）；`<netinet/in.h>`=地址数据结构；`<arpa/inet.h>`=格式转换（inet_addr/pton/ntop + htons 系列）；`<unistd.h>`=系统调用总入口（read/write/close，将来 AOF 的 fsync 也在这）。
- **read/write vs recv/send**：socket 上等价（read==recv(fd,..,0)）；send/recv 多 flags（MSG_PEEK/MSG_WAITALL/MSG_DONTWAIT/MSG_NOSIGNAL）。**write 向已关连接写会触发 SIGPIPE 默认杀进程**——已知债，W3 处理（MSG_NOSIGNAL 或全局忽略）。
- **perror 三层**：errno（线程局部，失败才写，成功不清零）→ strerror 编号译人话 → perror = 前缀+译文的打印器。纪律：先查返回值才看 errno。
- **bind vs connect**：bind=占位（声明主权），connect=出发（阻塞到三次握手完成）。客户端不 bind：临时端口够用且避免冲突，getsockname 可查。
- **转换门**：IP 进 inet 门（inet_addr 一步完成解析+字节序），端口进 hton 门（htons）。IP 已转网络序，无需再 htonl。

### C. C++ 并发库

- **atomic**：包装类，使单变量单操作原子+全核可见。接口：load/store/fetch_add/exchange/CAS(compare_exchange)。CAS 是无锁编程的心脏。边界：只保证单变量单操作，组合操作仍需锁。压测计数用 atomic 而非 mutex：++ 是读改写三步，竞争会丢计数；atomic 走硬件原子指令（lock xadd），比锁便宜几十倍。
- **mutex 本体**：两状态原子开关。lock()=原子地"0→非0成功返回；非0则挂起睡眠，解锁时被唤醒重试"。**锁住的不是数据，是自己的状态位；数据保护来自"所有线程遵守同一契约"的纪律**。
- **竞争与排队**：竞争失败的线程睡眠（不空转、0% CPU），唤醒后**重新竞争**——mutex 只有互斥承诺，**无 FIFO 公平保证**。
- **效率真相**：锁是纯开销，买到的是正确性。性能来自：临界区短、持锁不干活、竞争概率低。反例（实验 B）：持锁执行任务=4线程退化串行。
- **lock_guard vs unique_lock**：lock_guard=构造锁析构解、零开销、中途不能解；unique_lock=可中途解/配 cv.wait/可移动。cv.wait 需要"睡时解锁醒时加锁"，只有 unique_lock 干得了——接口硬约束非风格。
- **condition_variable 契约三律**：①wait 持锁调用且 pred 状态受同一把锁保护；②醒来必须重查 pred（治虚假唤醒**和**通知丢失——notify 落在"检查后睡下前"缝隙里）；③改条件的一方持过同一把锁。wait_for 限时版防永远睡死。
- **std::function 与类型擦除**：每个 lambda 类型独一无二写不出名字，队列只能一种类型 → 用"运行时小仓库+invoke/destroy 函数指针"替换编译期类型信息，对外只留统一接口。同款思想：sockaddr（手动版）、虚函数（继承版）。代价：间接调用一跳+闭包堆分配+无法内联 → 每秒2万次 enqueue 的固定税；热点出路是模板化任务队列（muduo 方案）。
- **functional 其他**：bind+占位符（旧主流，已被 lambda 取代）、ref/cref、std::hash 也住这。
- **emplace_back(worker)**：就地构造，线程启动一次归容器管。`emplace_back(thread(worker))` 编译不过——thread 禁止拷贝（两个对象管一个线程=灾难），只能 move；直接 emplace 参数最清晰。凡 `emplace_back(X(args))` 都是绕路。

### D. 架构与语义

- **buf vs string**：buf=原料容器（裸字节、无长度、无所有权，read/write 必须3参因为 C 接口只见字节）；string=成品（有长度、管内存）。`string data(buf, bytes)` 只取前 bytes 字节——buf 尾部是旧残留。惯例：栈上 buf 接收 → string 接管 → move 进任务。
- **lambda 捕获**：lambda=匿名类对象，捕获的变量是它的成员，创建那一刻冻结值（拷贝）或引用。`[fd, data=std::move(data)]` 右边是外层局部变量，所有权转移进闭包 O(1)。任务要跨线程存活，必须带上下文；`[&]` 在跨线程场景=dangling reference 事故，禁止。
- **move 三棒接力（全链零拷贝 1KB）**：main 诞生 data → move 进闭包 → move 进队列 → worker `move(front)+pop()`（front 只看不给所有权，move 拿走内容留空壳，pop 扔空壳）。move 只搬指针，源变空壳。
- **架构命名：半同步半反应堆（Half-Sync/Half-Reactive）**——主线程=Reactor（epoll_wait+accept+ET read，只干 I/O 事件），worker=同步干活，任务队列衔接。主线程不把 read 丢给 worker：epoll 通知绑定注册线程节奏，ET 循环必须榨干，read 留主线程；主线程是全系统咽喉，阻塞一毫秒所有连接等一毫秒。
- **RAII 三个化身**：lock_guard/unique_lock（异常安全白送）；thread 是反例（析构 terminate，C++20 jthread 是官方 RAII 版）；**fd 是下一个 RAII 目标**（手动 close 漏一处就泄漏→EMFILE，方向：FdGuard 类）。

### 面试总纲（90 秒叙事）

> 我实现了一个 mini Redis 的网络层。**接入层**用 epoll ET 模式管理大量连接，主线程事件循环 accept + 循环 read 到 EAGAIN；**计算层**用自研线程池处理回写，任务用 std::function 类型擦除统一类型，队列用 mutex+condition_variable 同步（wait 带 pred 防虚假唤醒与通知丢失），线程间传数据全靠 move 语义零拷贝；架构上是 Half-Sync/Half-Reactive：单 Reactor 线程处理 I/O + 工作线程同步执行。**测试层**自研多线程压测客户端（redis-benchmark/wrk 按协议验收无法测哑回显），atomic 计数测出基线 QPS≈2.2万。过程中验证过 ET 循环对 3KB 分包的拯救（1024+830+EAGAIN），做过去掉 pred 检查、持锁执行任务等破坏性实验来理解并发陷阱。下一步是 RESP 协议层。

**追问弹药库**（每个词都可展开三分钟）：
- ET/LT → 上升沿类比 + 重复事件账单归属
- 虚假唤醒 → pred 治两病：假唤醒+通知丢失
- mutex → 锁状态位不锁数据；契约论；无 FIFO；开销与临界区
- 类型擦除 → 小仓库+函数指针；sockaddr/虚函数同源；间接调用+堆分配的税
- move → 三棒接力零拷贝；front/pop 所有权交接
- QPS 21600 → 同步往返模型口径，W3/W7 同工具对比

## 2026-11-28 · RESP解析
- 协议层：resp解析
- RESP的格式分为两种：inline和数组
- 在设计解析代码时应该分别处理两种情况
- 数组模式：*x\r\n$x\r\nxxx\r\n
- *后面的数字为参数数量
- $后面的数字为该参数字符数量
- \r\n为结束符，表示该段数据结束
- inline模式：xxxxxxxxxx\r\n
- 也就是说inline模式只有一段数据
- 解析实现：
- 1.判断格式是inline还是数组
- 2.inline模式直接读取，直到读到\r\n，并返回OK（遇到空格把词分开，把读到的词装入argv）；若未读到\r\n，缓冲区却无其它内容，则返回Inconplete
- 3.数组模式分段读取，先读出参数量，然后循环遍历参数量；对于每段参数，先读取参数字符量，直接取子串，装入argv；读取过程中，如果遇到截断，则返回Incomplete;全部参数读取完成返回OK
- 4.将resp接入main：用map建立fd->buf的映射，用于续读截断数据；将write的内容根据解析结果改为"+OK"和"-ERR"，从此main不再是EchoServer，而是可以接收命令的服务器
- 新增数据结构：缓冲池 buffers std::map<int,std::string>; 解析结果 data_paras std::vector<std::string>;
- 表达式 a = b + c 的值是a，也就是b+c的结果
- 目前读取只需要读解析结果的开头（仅判断指令类型），接收上限是1024段参数，单个参数长度不超过64MB(64 * 1024 * 1024)

## 2026-11-30 · 命令层与存储层（mini_redis 类 + 命令表 + 基线压测）

### 1. 本次改动主要流程

1. 新建 include/mini_redis.h + src/mini_redis.cpp，类成员 db_（unordered_map）+ cmd_table_（map<string, function>），加入 CMake
2. 4.1 存储层：硬编码 set/get，回复类型手动拼（set→+OK / get→$len\r\nvalue\r\n / 不存在→$-1\r\n）
3. 4.2 参数校验：每个 handler 先查 args.size()
4. 4.3 命令表重构：构造函数里 cmd_table_["set"] = [this](args)->string{...} 注册；handle_command 查表 find→it->second(argv)，查不到→-ERR unknown command
5. 4.4 del：多 key 删除，erase 返回值累加，回 :N 整数回复
6. ping 命令：+PONG\r\n，为压测铺路
7. bench_client 修复：sizeof→strlen（\0 不上网）、send_len/recv_len 分离（发 6 收 7）
8. 协议硬化：read_num 升三态 NumResult{OK,Incomplete,Error}；Error 回复统一 -ERR protocol error；\r 透明化只认 \n 行尾

### 2. 遇到的问题与解决

| 问题 | 根因 | 解决 |
|---|---|---|
| get a 回 "set"（reply type byte 报错） | set(data_paras[1], data_paras[0]) 参数写反，db_["a"]="set" | 调试打印 [reply N bytes] 抓现行；教训：出事处≠犯错处，脏数据隔一次请求才爆雷 |
| 空行回 unknown command | inline 解析器 \r 走 default 分支 word+='\r'，空行 argv=["\r"] | \r 当透明字符跳过，只认 \n 行尾 |
| inline value 被污染（set a 1 存成 "1\r"） | 同上一根因的连锁病 | 同上修法 |
| *abc / $999... 无回复（错误沉默） | read_num 把"垃圾"和"未到齐"都返回 false→Incomplete，缓冲区躺尸体 | 升三态：看到 \n 但 num_str 空/垃圾/溢出→Error，没看到 \n→Incomplete。等得来的叫 Incomplete，等不来的叫 Error |
| C2 粘包 get 回 $-1 | 未定位（悬案），随 \r 修复消失 | notes 记悬案档案；悬案消失≠结案，git stash 可复现解剖 |
| lambda 编译报 inconsistent types | 第一个 return 是 const char*，后面是 string | 显式 ->std::string |
| bench QPS 假高 12 万 | 收发错位时只数 send 次数 | 协议对齐后才可信；真数字 ≈17k |
| bench 发送多 1 字节 | sizeof(req)=7 含 \0 上网 | strlen=6；\0 是内存概念，过网络是脏数据（与 buf_str(buf) 同源） |

### 3. 数据流动全流程（从启动到回复）

```text
启动：main() → signal(SIGPIPE, SIG_IGN) → socket/bind/listen(9999)
      → epoll_create1 → 注册 listen_fd(EPOLLIN|EPOLLET)
      → MiniRedis 实例（db_ + cmd_table_）→ ThreadPool pool(4)
      → epoll_wait 循环

请求一次 set a 1 的旅程：
redis-cli 编码 RESP → TCP → 内核接收缓冲区
  → epoll_wait 返回 fd 就绪（主线程）
  → read 循环到 EAGAIN（ET 必须榨干）
  → buffers[fd].append（per-connection 缓冲区，字节流→消息边界）
  → while(Agreement==OK) 三态解析器逐条切片
      ├ Incomplete → 不消费一字节，等下次 read（半包）
      ├ Error → 回 -ERR protocol error + clear 缓冲区
      └ OK → argv 就绪 → handle_command（主线程同步执行）
            → tolower(argv[0]) 查 cmd_table_
            → handler：参数校验 → db_[key]=value → 组回复 "+OK\r\n"
  → write 回客户端（经线程池 enqueue 或主线程直写）
  → 客户端 redis-cli 按类型字节（+/-$/:）解析展示

连接关闭：read 返回 0 → epoll_ctl DEL → close → buffers.erase(fd)（防 fd 复用继承残渣）
```

### 4. 项目层级规划（与真实 Redis 同源）

```text
┌─ 第①层 网络层 ✅ v0.2   epoll ET + 非阻塞 + 线程池（I/O多路复用）
├─ 第②层 协议层 ✅ v0.3   RESP 解析器 + per-connection 缓冲区（字节流→命令）
├─ 第③层 命令/存储层 ✅ v0.4  命令表分发 + unordered_map 存储（命令→数据）
├─ 第④层 持久化层 W6      AOF 追加日志
└─ 压测贯穿   自研 bench_client（W7 同工具对比）
```

### 5. 当前设计的优势

1. **事件驱动高并发**：单主线程 epoll 管全部连接，连接数增长不需要线程数跟着涨（阻塞版 4 连接=4 线程，本版 4000 连接仍是 1 个 I/O 线程）
2. **ET+非阻塞榨干内核**：一次通知循环读干净，减少 epoll_wait 唤醒次数
3. **协议与网络解耦**：三态解析器只认字节，不关心 fd；换协议只动 resp.cpp
4. **命令与协议解耦**：命令表=名字→handler 的映射，加新命令=注册一个 lambda，main/解析零改动（开闭原则）
5. **缓冲区统一解决粘包半包**：Incomplete 零消费，天然抗 TCP 任意切分
6. **主线程同步执行命令**：与真 Redis 同款选择，db_ 天然无锁，省掉并发控制开销
7. **可量化**：基线 17k QPS（4 连接 PING 全协议栈），W7 有对比锚点

## 2026-12-8 · 命令补全 + 过期机制 + 单线程执行论证

### 1. 本次改动

1. 新命令：keys（首个数组回复 *N）、flushall、exists/append/strlen（三个:N整数回复）、set EX
2. Entry 结构：db_ 从 map<string,string> 升级为 map<string,Entry{value,expire_at}>
3. find_alive(key)：统一活key入口——一次find+过期判断+残骸清理；is_expired/check_time static工具函数
4. keys 两步走：先收集活key名，遍历完统一删过期的（避免遍历中erase=迭代器失效UB）
5. set 全量覆盖：无论带不带EX，expire_at 一并重置（覆盖=复活）
6. Entry 嵌套为 MiniRedis 私有类型（最小可见性：内部实现细节不外泄，保留换实现自由）

### 2. 设计决策：过期时间存 Entry（方案B）而非平行 map（方案A）

理由：不变量内聚——值和过期时间同生共死（一次赋值、一次erase），不存在"写了值忘写时间/删了值忘了删时间"的中间态；A方案两容器同步全靠自律。注意边界：Entry消除的是逻辑上的部分更新，不提供crash原子性（那是W6 AOF的事）。
EX协议层单位=秒，存储层=绝对截止时间戳(now_ms + s*1000)——存截止时刻零维护，惰性删除的前提。时间源必须 steady_clock（单调，免疫NTP回拨）。

### 3. 踩坑与修复（review抓出的）

- `argv.size()!=3 || argv.size()!=5` 恒真——德摩根：取反时||必须翻&&
- lambda的size==5分支掉出末尾没return——返回string的函数不return=UB
- stoi("abc")直接抛invalid_argument没接=crash——先验纯数字再转；pos参数是size_t*
- 普通set只改value没重置expire_at——覆盖语义破了一半，改整体赋值{value, 0}
- 编译四连：嵌套类型出类要挂姓MiniRedis::Entry；static只在类内声明写；static函数不能调非static（check_time本就该static）；steady_clock住在std::chrono里
- 错误消息里命令名忘改（'set'出现在keys的报错里）——复制粘贴债

### 4. 5.4 压轴论证：命令执行为什么留主线程（Redis本尊同款选择）

结论：read/epoll/命令执行全留主线程串行，线程池只管write。
① 命令是哈希表上的微秒级内存操作，多线程化收益≈0
② 并发访问db_（非线程安全容器，并发读写=UB）必须加锁；4个worker在锁上排队=等效串行，还倒贴4份线程调度开销——负优化
③ 串行执行天然保证命令顺序=日志顺序，W6的AOF重放才和真实历史一致；还省掉全部锁代码
平衡句：线程池不是没用——write是慢操作且回复入队前已拼成不可变字符串，无共享数据竞争；线程池管I/O，不管计算。
Redis单线程扛10万QPS的原因：瓶颈在网络I/O（epoll解决），不在命令计算。

### 5. 验收

- 过期全套：ex abc/ex 0 拒绝✓、过期后get nil/exists 0/append从零创建✓、keys遍历中惰性清理✓、覆盖重置expire_at✓、无EX永不过期✓
- 回归：半包/粘包/ping✓；QPS≈17000（与W4持平，过期机制零成本）
- tag v0.7

### 6. read/epoll 在主线程，命令执行（handle_command）也在主线程，只有 write 丢进了 4 线程池。要不要把命令执行也下沉到线程池？
- 命令执行留在主线程串行
- 因为命令执行底层使用哈希表，是微秒级的内存操作，多线程优化收益极低
- 并发访问需要加锁维护数据一致性，4个worker在锁上排队，还需要额外花费调度开销，这是一个负优化
- 串行执行能保证命令顺序，和日志顺序一致
- 当前mini_redis的瓶颈在网络I/O，命令执行效率很高，当前QPS约1.7w/s

## 2026-12-12 W6：AOF 持久化（追加日志 + 重放 + 恢复判决）

### 主要流程
1. 6.1 规格：日志记原始字节流（原样重放）；白名单 IsWriteCommand（set/del/append/flushall）；执行成功才记（reply[0]!='-'）；铁律顺序 = 执行→判断→记日志→回复
2. AppendLog：::open(O_WRONLY|O_CREAT|O_APPEND) 拿 fd（选 POSIX 因 ofstream 无 fd 不能 fsync）；write 检查返回值；::fsync 真落盘；fd<0 静默不拦启动
3. ExecuteCommand(argv, raw) 打包小写化+handle+判决+记日志，main 只喂切片；重放不记日志 = 直接调私有 handle_command
4. 6.2 LoadAof：open O_RDONLY（ENOENT=首次启动正常）；4096 循环读→Agreement 三态；中段 Error=账本损坏拒载 return false；尾部 Incomplete=截断警告放行；Entry 存绝对截止时间戳→过期跨重启自然成立
5. 6.3 崩溃测试：T1 写入中 kill -9 → 最后一条完整命令（半条命令进不了 AOF：落盘在 Agreement 切完整之后）；T2 半条命令处决→last 不存在✓

### 问题与解决
| 问题 | 根因 | 解决 |
|---|---|---|
| 空行"\r\n"让服务器崩 | execute_commend 无条件 argv[0] 解引用，空 argv UB | 开头 empty guard；教训：函数入口先验证参数前提 |
| 重放时崩 | *raw_out 无条件解引用，重放不传第三参 | if(raw_out!=nullptr) 两处 |
| keys 列出僵尸 key | 惰性删除只在访问时清，遍历不触发 | is_expired 过滤；先攒 body 再拼 *N 头（计数=实际条数） |
| set ex 大数服务器崩 | stoi("99999999999") 抛 out_of_range 未捕获 | all_digits + 长度>10 防线；教训：解析用户输入先想"会不会抛" |
| 残尾不报错 | perror 用于业务判决，errno 陈旧打出 ": Success" | 改 fprintf "[aof] truncated %zu bytes"；判据：内核错误用 perror，业务判决用 fprintf |
| 部分写静默 | write 返回值没检查 | wr_num!=raw.size() 检查 |

### 核心认识
- kill -9 测不到 fsync 的价值：进程死内核收发室还在；fsync 防的是断电（收发室一起没了）
- 截断分支是防御纵深非常态：日常残尾被"完整才落盘"挡在门外，它只兜外力破坏（head -c -3 人工验证 ✅ truncated 28 bytes）
- 每层防御都盼自己永远不上场，但每一层都得在场

## 2026-12-12 W7：压测对比（fsync 成本实证 + everysec）

### 三行对照表（bench_client 自研，4 连接往返）
| 配置 | QPS | 说明 |
|---|---|---|
| PING 无AOF（v0.4基线） | ~17,000 | 纯协议+命令表开销 |
| SET + AOF + fsync | ~490 | ↓97%：fsync 单项 |
| SET + AOF 无 fsync | ~13,900 | ↓18%：写命令本身 |
| SET + everysec（自实现） | 待测 | 预期回到 ~13.9k |

### 核心认识
- write 只到页缓存；fsync = 强制刷物理介质 + 睡到完成。数据链：内核页缓存→VM边界→NTFS→磁盘缓存flush→闪存，2ms = 一串过路费；内存 100ns / SSD 随机写 100µs / fsync 0.5~10ms，差 4~6 个数量级
- fsync 是全局串行点：4 连接共享一个 fd 排队，磁盘一秒只肯刷 500 次 → CPU 速度被磁盘速度封顶
- everysec 本质：把 2ms/次的罚款改成一秒一次的包月，代价=最多丢 1 秒。真 Redis 默认策略的实证复现
- bench 教训：PING 不进白名单，测 AOF 成本必须打写命令——压测先确认"测的变量真的发生了"