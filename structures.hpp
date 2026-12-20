#pragma once
#include <atomic>

// Each node is published once and stays alive until all workers join.
struct Node {
    int value = 0;
    std::atomic<Node*> next{nullptr};
};
static_assert(std::atomic<Node*>::is_always_lock_free);

class TreiberStack {
    std::atomic<Node*> top{nullptr};
public:
    void push(Node& node) {
        Node* old = top.load();
        do {
            node.next.store(old);
        } while (!top.compare_exchange_weak(old, &node));
    }

    bool pop(int& out) {
        Node* old = top.load();
        while (old) {
            Node* next = old->next.load();
            if (top.compare_exchange_weak(old, next)) {
                out = old->value;
                return true;
            }
        }
        return false;
    }
};

class MichaelScottQueue {
    Node dummy;
    std::atomic<Node*> head{&dummy}, tail{&dummy};
public:
    void push(Node& node) {
        for (;;) {
            Node* last = tail.load();
            Node* next = last->next.load();
            if (last != tail.load()) continue;
            if (next) {
                tail.compare_exchange_strong(last, next); // help a prior enqueue
            } else if (last->next.compare_exchange_strong(next, &node)) {
                tail.compare_exchange_strong(last, &node);
                return;
            }
        }
    }

    bool pop(int& out) {
        for (;;) {
            Node* first = head.load();
            Node* last = tail.load();
            Node* next = first->next.load();
            if (first != head.load()) continue;
            if (!next) return false;
            if (first == last) {
                tail.compare_exchange_strong(last, next);
            } else if (head.compare_exchange_strong(first, next)) {
                out = next->value; // next becomes the new dummy
                return true;
            }
        }
    }
};
