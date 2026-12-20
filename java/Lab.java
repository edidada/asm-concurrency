import java.lang.invoke.VarHandle;
import java.util.concurrent.Phaser;
import java.util.concurrent.atomic.*;
import java.util.function.IntConsumer;

public class Lab {
    static final int N = 100_000;
    static long guarded;

    static void pair(IntConsumer task) throws InterruptedException {
        Thread a = new Thread(() -> task.accept(0));
        Thread b = new Thread(() -> task.accept(1));
        a.start();
        b.start();
        a.join();
        b.join();
    }

    static void check(String name, long actual, long expected) {
        System.out.println(name + " = " + actual);
        if (actual != expected) throw new AssertionError(name);
    }

    static void buffering(boolean fence) throws InterruptedException {
        var x = new AtomicInteger();
        var y = new AtomicInteger();
        var phase = new Phaser(2);
        int[] result = new int[2], zeros = {0};
        pair(id -> {
            for (int i = 0; i < 10000; i++) {
                if (id == 0) { x.set(0); y.set(0); }
                phase.arriveAndAwaitAdvance();
                (id == 0 ? x : y).setOpaque(1);
                if (fence) VarHandle.fullFence();
                result[id] = (id == 0 ? y : x).getOpaque();
                phase.arriveAndAwaitAdvance();
                if (id == 0 && result[0] + result[1] == 0) zeros[0]++;
            }
        });
        if (fence) check("fullFence both zero", zeros[0], 0);
        else System.out.println("opaque both zero = " + zeros[0]);
    }

    public static void main(String[] args) throws InterruptedException {
        var value = new AtomicLong();
        var phase = new Phaser(2);
        pair(id -> {
            long old = value.get();
            phase.arriveAndAwaitAdvance();
            value.set(old + 1);
        });
        check("lost update", value.get(), 1);
        value.set(0);
        pair(id -> { for (int i = 0; i < N; i++) value.getAndIncrement(); });
        check("fetch-add", value.get(), 2*N);
        value.set(0);
        pair(id -> {
            for (int i = 0; i < N; i++) {
                long old;
                do { old = value.get(); } while (!value.compareAndSet(old, old+1));
            }
        });
        check("CAS", value.get(), 2*N);
        var busy = new AtomicBoolean();
        pair(id -> {
            for (int i = 0; i < N; i++) {
                while (!busy.compareAndSet(false, true)) Thread.onSpinWait();
                guarded++;
                busy.set(false);
            }
        });
        check("spin", guarded, 2*N);
        guarded = 0;
        pair(id -> {
            for (int i = 0; i < N; i++) synchronized (Lab.class) { guarded++; }
        });
        check("monitor", guarded, 2*N);
        for (int stride : new int[]{1, 8}) {
            var slots = new AtomicLongArray(stride+1);
            long start = System.nanoTime();
            pair(id -> { for (int i = 0; i < N; i++) slots.getAndIncrement(id*stride); });
            check("stride " + stride*8 + " bytes, " + (System.nanoTime()-start)/1000 + " us",
                  slots.get(0)+slots.get(stride), 2*N);
        }
        buffering(false);
        buffering(true);
    }
}
