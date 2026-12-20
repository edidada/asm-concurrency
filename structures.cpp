#include "structures.hpp"
#include <barrier>
#include <iostream>
#include <memory>
#include <thread>

#if defined(STACK_TEST)
using Container = TreiberStack;
constexpr bool lifo = true;
#else
using Container = MichaelScottQueue;
constexpr bool lifo = false;
#endif

int main() {
    Node a{1}, b{2}, c{3};
    Container order;
    int v;
    if (order.pop(v)) return 1;
    order.push(a);
    order.push(b);
    if (!order.pop(v) || v != (lifo ? 2 : 1)) return 2;
    if (!order.pop(v) || v != (lifo ? 1 : 2) || order.pop(v)) return 3;
    order.push(c);
    if (!order.pop(v) || v != 3 || order.pop(v)) return 4;

    constexpr int total = 100000;
    auto nodes = std::make_unique<Node[]>(total);
    auto seen = std::make_unique<std::atomic<int>[]>(total);
    Container items;
    std::barrier<> start(4);
    std::atomic<int> finished{0};
    std::atomic<bool> bad{false};
    auto produce = [&](int id) {
        start.arrive_and_wait();
        for (int i=id; i<total; i+=2) {
            nodes[i].value = i;
            items.push(nodes[i]);
        }
        ++finished;
    };
    auto consume = [&] {
        start.arrive_and_wait();
        for (;;) {
            int value;
            bool done = finished.load() == 2;
            if (!items.pop(value)) {
                if (done) return;
                std::this_thread::yield();
                continue;
            }
            if (value < 0 || value >= total || seen[value].fetch_add(1) != 0)
                bad = true;
        }
    };
    std::thread p(produce, 0), q(produce, 1), r(consume), s(consume);
    p.join();
    q.join();
    r.join();
    s.join();
    if (bad || items.pop(v)) return 5;
    for (int i=0; i<total; ++i)
        if (seen[i].load() != 1) return 6;
    std::cout << (lifo ? "Treiber LIFO" : "Michael-Scott FIFO")
              << " passed, 2 producers + 2 consumers, 100000 unique values\n";
}
