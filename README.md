# x86-64 汇编与多线程

用 C++20 创建线程，用 NASM 实现原子读改写和内存屏障。先读 [lab.cpp](lab.cpp) 的 main，再对照 [ops.asm](ops.asm) 中的同名函数。

## 构建与测试

需要 CMake 3.20+、Ninja、NASM 和支持 C++20 std::barrier 的编译器。Windows 请在 VS 2022 x64 开发者终端中执行，确保 nasm 在 PATH 中。Ubuntu 可用 `sudo apt install build-essential cmake ninja-build nasm`。Intel Mac 安装 Xcode 命令行工具及 `brew install cmake ninja nasm`。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --verbose
ctest --test-dir build -V
```

[GitHub Actions](.github/workflows/build.yml) 在三个系统上执行相同检查。Windows 使用 win64、RCX 传首参，Linux 使用 elf64、RDI，macOS 使用 macho64、RDI 并给 C 符号加下划线。返回旧值用 RAX。仅支持 x86-64 目标。

## 如何读输出

| 实验 | 观察与判定 |
| --- | --- |
| lost update | 两个线程先各自读取 0，在同步点会合，再各自写入 1。最终值必须是 1。每次访问都用 relaxed 原子操作，避免普通 C++ 共享变量并发自增的数据竞争和未定义行为。 |
| ADD / XADD / CAS | 两线程各加 10 万次，结果均须为 20 万。LOCK ADD 只更新内存，LOCK XADD 还返回旧值。LOCK CMPXCHG 比较失败时把当前值装入 RAX，重算候选值后重试。并发期间只有汇编访问该计数器。 |
| spin / mutex | 用 acquire 获取自旋锁，用 release 解锁，保护普通计数器。解锁与随后读到该释放值的加锁建立同步关系。PAUSE 只用于等待提示。对照组用 std::mutex。 |
| adjacent / padded | 两线程分别更新自己的原子变量，间隔 8 或 64 字节。在 64 字节缓存行上，相邻变量可能因争用同一行而变慢。计时包含线程启动，未绑核，只检查总数。 |
| Store Buffering | 每轮清零 x 和 y，线程 A 写 x 再读 y，B 写 y 再读 x。两个写入都可能还在各自的存储缓冲区中。relaxed 下双方读零次数允许为 0。两边都在写后读前调用 MFENCE 时要求该次数为 0。 |

屏障实验检验当前 x86-64 编译结果。外部汇编调用的效果依赖工具链，不能直接当作可移植的 C++ 内存模型证明。

## 进阶实验 10–12

### Linux Futex 互斥锁

[futex.cpp](futex.cpp) 用 32 位状态字实现进程内互斥锁。0 表示空闲，1 表示已持有，2 表示已持有且可能有人等待。无竞争时 CAS 从 0 改为 1，全程在用户态完成。竞争者交换为 2，若旧值为 0 就获得锁，否则调用 FUTEX_WAIT_PRIVATE。内核只在状态仍为 2 时阻塞，避免错过提前发生的解锁。被唤醒、收到信号或值已改变时都重新竞争。

解锁用 release 交换为 0，旧值为 2 时唤醒一人。慢路径获得锁后保留状态 2，确保下次解锁继续唤醒等待者。成功获取使用 acquire，临界区对计数器的写入对下一位持锁者可见。主线程先持锁直到出现等待尝试，再让四个线程各自累加 5 万次。wait attempts 包含未真正睡眠的调用。Windows 和 macOS 不构建此 Linux 专用目标。

### 无锁栈与无锁队列

[structures.hpp](structures.hpp) 使用 C++ 原子指针，编译期检查指针操作始终无锁。为便于分析，使用默认的顺序一致性内存序。

| 结构 | 插入的线性化点 | 成功删除的线性化点 |
| --- | --- | --- |
| Treiber 栈 | CAS 将 top 指向新节点 | CAS 将 top 改为原栈顶的后继 |
| Michael–Scott 队列 | CAS 将尾节点的空 next 链接到新节点 | CAS 将 head 推进到下一节点，该节点成为新哨兵 |

队列的 tail 可以暂时落后，其他线程会帮助推进。栈读到空 top 时判空，队列在确认 head 未变且其后继为空时判空。无锁保证系统整体能取得进展，单个线程仍可能反复重试。

**节点生命周期** 每次 push 必须提供一个全新节点。调用方预分配节点，发布后不得修改值或再次入列，所有线程 join 后才释放。这避免了地址复用造成的 ABA 和悬空指针，代价是内存随累计插入次数增长。长期运行的容器还需要安全回收机制，例如危险指针。

[测试程序](structures.cpp) 先验证空容器、LIFO/FIFO 和清空后再次插入，再用两个生产者和两个消费者并发处理 10 万个不同编号，逐项检查恰好消费一次。压力测试可发现丢失和重复，无法证明所有交错都满足线性一致性。在 Actions 的 CTest 日志中查看 stack、queue 和 Linux 上的 futex。

## 同一组实验的五种语言实现

在 [Actions](https://github.com/edidada/asm-concurrency/actions/workflows/build.yml) 展开任一 x86-64 系统的任务，分别查看 C17、Java、Go、Rust、C# 步骤。各程序独立运行，不依赖 C++ 或外部汇编。每个版本先让两名执行者都读到旧值再写回，检查最终值为 1。随后分别用原子加法、CAS 循环、自旋锁、互斥锁各完成 20 万次更新。任一计数错误都会以非零状态退出。

| 源码 | 原子加法与 CAS | 互斥 | Store Buffering 对照 |
| --- | --- | --- | --- |
| [C17](c/lab.c) | atomic_fetch_add / atomic_compare_exchange_weak | pthread_mutex 或 Windows 临界区 | relaxed 与 seq_cst 栅栏 |
| [Java 21](java/Lab.java) | AtomicLong.getAndIncrement / compareAndSet | synchronized | opaque 与 VarHandle.fullFence |
| [Go](go/lab.go) | atomic.Int64.Add / CompareAndSwap | sync.Mutex | 标准原子操作已提供顺序一致性，只测这一组 |
| [Rust](rust/lab.rs) | AtomicUsize::fetch_add / compare_exchange_weak | Mutex | Relaxed 与 fence(SeqCst) |
| [C# .NET 8](csharp/Program.cs) | Interlocked.Increment / CompareExchange | lock | Volatile 与 Thread.MemoryBarrier |

每个版本还比较两个计数器相距 8 和 64 字节时的耗时。数组起始地址、线程调度和 JIT 预热都会影响结果，不能保证相邻元素总在同一缓存行，也不要直接按耗时给语言排名。内存序实验每组运行 1 万轮。弱顺序下只记录双方读零次数，强顺序组要求为 0。不同语言的内存模型各有定义，表中对应的是实验角色。

## 三种 x86-64 汇编写法

CMake 保留原来的 NASM 目标，并在对应系统上用同一个 [lab.cpp](lab.cpp) 重新链接第二个可执行文件。对照 ticket 函数，XADD 将内存旧值放回 RAX，三个版本都用 LOCK 确保读改写原子性。

| CTest 名称 | 工具链和源码 | XADD 写法 |
| --- | --- | --- |
| concurrency | 三平台 [NASM](ops.asm) | `lock xadd [ptr1], rax` |
| lab_masm | Windows MSVC [MASM / ml64](asm/windows.asm) | `lock xadd QWORD PTR [rcx], rax` |
| lab_att | Linux [GNU as / AT&T](asm/linux.s) | `lock xaddq %rax, (%rdi)` |

MASM 和 NASM 把目标操作数写在前面。AT&T 将源操作数放在前面，寄存器有 % 前缀，q 后缀指定 64 位宽度。首参寄存器由平台 ABI 决定。两个新增文件均实现 locked_add、ticket、cas_increment 和 full_fence。
