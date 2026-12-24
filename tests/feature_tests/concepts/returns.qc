concept Addable {
    all_of(Proving p) {
        p + p;
    }
}
concept Wraps<T> {
    1_of {
        T get();
        T get(Self self);
    }
}
class Box<T> {
    T val;
    T get() {
        return this->val;
    }
    Addable test() {
        return 2;
    }
    Addable test_g<T>(T i) {
        return i + i;
    }
}
Wraps<int> make_box(int x) {
    return Box<int>{x};
}
Wraps<int> duplicate() {
    return Box<int>{0};
}
Addable add(int a, int b) {
    return a + b;
}
Addable non_generic_duplicate(int a, int b) {
    return a + b;
}
Addable test_g<T>(T i) {
    return i + i;
}
concept Empty {
}
Box<int> proves Empty with_proof { // I know this is a bad way to test this but like i'm way too tired to figure out a reasonable test concept.
    Addable set(int val) {
        this->val = val;
        return val;
    }
};
int main() {
    Box<int> b = make_box(40);
    return add(b.get(), 2);
}
