#include <IO, std/io.hqc>
concept CoroutineFrame<T> {
    all_of(Proving p) {
        void _step();
        void _drop();
        bool _ready();
        bool _done();
        void _suspend(void *caller_frame, fn (void *output) -> void caller_step);
        T _resume();
    }
}
// simplest test: basic corutines
CoroutineFrame<int> add_async(int a, int b) {
    co_return a + b;
}

// next simplest: sub-routine
CoroutineFrame<int> fma_async(int a, int b, int c) {
    co_return (co_await add_async(a, b)) * c 
}
// next simplest: actual pausing
void *parked_frame = nullptr;
fn (void *output) -> void parked_step = nullptr;
class Pause {
    bool done = false;
    void _step() { this->done = true; }
    void _drop() {}
    bool _ready() { return this->done; }
    void _suspend(void *caller_frame, fn (void *output) -> void caller_step) {
        parked_frame = caller_frame;
        parked_step = caller_step;
    }
    void _resume() {}
};
CoroutineFrame<int> suspend_test() {
    IO::qout("before await\n");
    co_await Pause{}; // pauser
    IO::qout("resumed\n");
    co_return 42;
}
// next simplest: variables between
CoroutineFrame<int> addmul(int a) {
    int x = a + 5;
    co_await Pause{};
    co_return x * 2;
}
// next simplest: yield
CoroutineFrame<int> yield_test(int start) {
    co_yield start;
    co_yield start + 1;
    co_return start + 2;
}
// next simplest: control flow
CoroutineFrame<int> loop_test(int n) {
    int sum = 0;
    for (int i = 0; i < n; i = i + 1) {
        if (i % 2 == 0) { co_await Pause{}; }
        sum = sum + i;
    }
    co_return sum;
}
int main() {
    auto t = suspend_test();
    t._step();
    IO::qout("paused\n");
    parked_step(parked_frame);
    IO::qout("%i\n", t._resume());
    t._drop();
    return 0;
}
CoroutineFrame<int> inner_defer(int *log) {
    defer { *log = *log + 5; };
    co_await Pause{};
    co_return 0;
}
CoroutineFrame<int> outer_drop(int *log) {
    co_await inner_defer(log);
    co_return 0;
}
CoroutineFrame<int> early_exit(bool stop) {
    if (stop) { co_return 1; }
    co_await Pause{};
    co_return 2;
}
CoroutineFrame<T> echo<T>(T val) {
    co_await Pause{};
    co_return val;
}
class Counter {
    int base = 10;
    CoroutineFrame<int> compute(int x) {
        co_await Pause{};
        co_return this->base + x;
    }
};
CoroutineFrame<int> dual_await_test() {
    co_return (co_await addmul(3)) + (co_await addmul(4));
}
CoroutineFrame<int> drop_test(int *log) {
    defer { *log = *log + 1; };
    co_yield 1;
    defer { *log = *log + 10; };
    co_yield 2;
    co_return 0;
}
