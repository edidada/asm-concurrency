use std::sync::atomic::{fence, AtomicBool, AtomicUsize, Ordering::*};
use std::sync::{Barrier, Mutex};
use std::thread;
use std::time::Instant;

const N: usize = 100_000;

fn pair(f: impl Fn(usize) + Sync) {
    thread::scope(|s| {
        s.spawn(|| f(0));
        s.spawn(|| f(1));
    });
}

fn check(name: &str, value: usize, expected: usize) {
    println!("{name} = {value}");
    assert_eq!(value, expected);
}

fn buffering(strong: bool) {
    let phase = Barrier::new(2);
    let words = [AtomicUsize::new(0), AtomicUsize::new(0)];
    let result = [AtomicUsize::new(0), AtomicUsize::new(0)];
    let zeros = AtomicUsize::new(0);
    pair(|id| {
        for _ in 0..10000 {
            if id == 0 {
                words[0].store(0, Relaxed);
                words[1].store(0, Relaxed);
            }
            phase.wait();
            words[id].store(1, Relaxed);
            if strong {
                fence(SeqCst);
            }
            result[id].store(words[1-id].load(Relaxed), Relaxed);
            phase.wait();
            if id == 0 && result[0].load(Relaxed) + result[1].load(Relaxed) == 0 {
                zeros.fetch_add(1, Relaxed);
            }
        }
    });
    if strong {
        check("SeqCst fence both zero", zeros.load(Relaxed), 0);
    } else {
        println!("relaxed both zero = {}", zeros.load(Relaxed));
    }
}

fn main() {
    let value = AtomicUsize::new(0);
    let loaded = Barrier::new(2);
    pair(|_| {
        let old = value.load(Relaxed);
        loaded.wait();
        value.store(old + 1, Relaxed);
    });
    check("lost update", value.swap(0, Relaxed), 1);
    pair(|_| {
        for _ in 0..N {
            value.fetch_add(1, Relaxed);
        }
    });
    check("fetch-add", value.swap(0, Relaxed), 2 * N);
    pair(|_| {
        for _ in 0..N {
            let mut old = value.load(Relaxed);
            while let Err(current) = value.compare_exchange_weak(old, old + 1, Relaxed, Relaxed) {
                old = current;
            }
        }
    });
    check("CAS", value.swap(0, Relaxed), 2 * N);
    let busy = AtomicBool::new(false);
    pair(|_| {
        for _ in 0..N {
            while busy.swap(true, Acquire) {
                std::hint::spin_loop();
            }
            // Split load/store keeps this example entirely in safe Rust.
            value.store(value.load(Relaxed) + 1, Relaxed);
            busy.store(false, Release);
        }
    });
    check("spin", value.load(Relaxed), 2 * N);
    let count = Mutex::new(0);
    pair(|_| {
        for _ in 0..N {
            *count.lock().unwrap() += 1;
        }
    });
    check("mutex", count.into_inner().unwrap(), 2 * N);
    for stride in [1, 8] {
        let slots = [const { AtomicUsize::new(0) }; 9];
        let start = Instant::now();
        pair(|id| {
            for _ in 0..N {
                slots[id * stride].fetch_add(1, Relaxed);
            }
        });
        check(
            &format!("stride {} bytes, {:?}", stride * 8, start.elapsed()),
            slots[0].load(Relaxed) + slots[stride].load(Relaxed),
            2 * N,
        );
    }
    buffering(false);
    buffering(true);
}
