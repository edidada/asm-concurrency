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

屏障实验检验当前 x86-64 编译结果。外部汇编调用的效果依赖工具链，不能直接当作可移植的 C++ 内存模型证明。实验覆盖附件中的核心并发主题，未实现 8086 入门、Linux 专用 futex 和无锁栈或队列。
