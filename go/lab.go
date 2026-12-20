package main

import (
	"fmt"
	"runtime"
	"sync"
	"sync/atomic"
	"time"
)

const n = 100000

func pair(run func(int)) {
	var done sync.WaitGroup
	done.Add(2)
	for id := 0; id < 2; id++ {
		go func(i int) {
			defer done.Done()
			run(i)
		}(id)
	}
	done.Wait()
}

func check(name string, actual, expected int64) {
	fmt.Println(name, "=", actual)
	if actual != expected {
		panic(name)
	}
}

// A rendezvous in each direction separates successive rounds.
func barrier() func(int) {
	ch := make(chan struct{})
	return func(id int) {
		if id == 0 {
			ch <- struct{}{}
			<-ch
		} else {
			<-ch
			ch <- struct{}{}
		}
	}
}

func buffering() {
	phase := barrier()
	var words [2]atomic.Int64
	var result [2]int64
	var zeros int64
	pair(func(id int) {
		for i := 0; i < 10000; i++ {
			if id == 0 {
				words[0].Store(0)
				words[1].Store(0)
			}
			phase(id)
			words[id].Store(1)
			result[id] = words[1-id].Load()
			phase(id)
			if id == 0 && result[0]+result[1] == 0 {
				zeros++
			}
		}
	})
	check("SC both zero", zeros, 0)
}

func main() {
	var value atomic.Int64
	loaded := barrier()
	pair(func(id int) {
		old := value.Load()
		loaded(id)
		value.Store(old + 1)
	})
	check("lost update", value.Load(), 1)
	value.Store(0)
	pair(func(id int) {
		for i := 0; i < n; i++ {
			value.Add(1)
		}
	})
	check("add", value.Load(), 2*n)
	value.Store(0)
	pair(func(id int) {
		for i := 0; i < n; i++ {
			for {
				old := value.Load()
				if value.CompareAndSwap(old, old+1) {
					break
				}
			}
		}
	})
	check("CAS", value.Load(), 2*n)
	var busy atomic.Bool
	var count int64
	pair(func(id int) {
		for i := 0; i < n; i++ {
			for !busy.CompareAndSwap(false, true) {
				runtime.Gosched()
			}
			count++
			busy.Store(false)
		}
	})
	check("spin", count, 2*n)
	count = 0
	var mutex sync.Mutex
	pair(func(id int) {
		for i := 0; i < n; i++ {
			mutex.Lock()
			count++
			mutex.Unlock()
		}
	})
	check("mutex", count, 2*n)
	for _, stride := range []int{1, 8} {
		var slots [9]atomic.Int64
		start := time.Now()
		pair(func(id int) {
			for i := 0; i < n; i++ {
				slots[id*stride].Add(1)
			}
		})
		check(fmt.Sprintf("stride %d bytes, %v", stride*8, time.Since(start)),
			slots[0].Load()+slots[stride].Load(), 2*n)
	}
	buffering()
}
