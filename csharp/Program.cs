using System.Diagnostics;

const int N = 100_000;

static void Pair(Action<int> run)
{
    var a = new Thread(() => run(0));
    var b = new Thread(() => run(1));
    a.Start();
    b.Start();
    a.Join();
    b.Join();
}

static void Check(string name, long actual, long expected)
{
    Console.WriteLine($"{name} = {actual}");
    if (actual != expected) throw new Exception(name);
}

static void Buffering(bool fence)
{
    using var phase = new Barrier(2);
    int[] words = new int[32], result = new int[2];
    int zeros = 0;
    Pair(id => {
        for (int i = 0; i < 10000; i++)
        {
            if (id == 0) words[0] = words[16] = 0;
            phase.SignalAndWait();
            Volatile.Write(ref words[id*16], 1);
            if (fence) Thread.MemoryBarrier();
            result[id] = Volatile.Read(ref words[(1-id)*16]);
            phase.SignalAndWait();
            if (id == 0 && result[0]+result[1] == 0) zeros++;
        }
    });
    if (fence) Check("MemoryBarrier both zero", zeros, 0);
    else Console.WriteLine($"Volatile both zero = {zeros}");
}

long value = 0;
using var loaded = new Barrier(2);
Pair(id => {
    long old = Volatile.Read(ref value);
    loaded.SignalAndWait();
    Volatile.Write(ref value, old+1);
});
Check("lost update", value, 1);
value = 0;
Pair(id => {
    for (int i = 0; i < N; i++) Interlocked.Increment(ref value);
});
Check("increment", value, 2*N);
value = 0;
Pair(id => {
    for (int i = 0; i < N; i++)
    {
        long old;
        do { old = Volatile.Read(ref value); }
        while (Interlocked.CompareExchange(ref value, old+1, old) != old);
    }
});
Check("CAS", value, 2*N);
value = 0;
int busy = 0;
Pair(id => {
    for (int i = 0; i < N; i++)
    {
        while (Interlocked.Exchange(ref busy, 1) != 0) Thread.SpinWait(4);
        value++;
        Volatile.Write(ref busy, 0);
    }
});
Check("spin", value, 2*N);
value = 0;
object gate = new();
Pair(id => {
    for (int i = 0; i < N; i++) lock (gate) { value++; }
});
Check("monitor", value, 2*N);
foreach (int stride in new[] {1, 8})
{
    long[] slots = new long[stride+1];
    var timer = Stopwatch.StartNew();
    Pair(id => {
        for (int i = 0; i < N; i++) Interlocked.Increment(ref slots[id*stride]);
    });
    Check($"stride {stride*8} bytes, {timer.Elapsed.TotalMicroseconds} us",
          slots[0]+slots[stride], 2*N);
}
Buffering(false);
Buffering(true);
