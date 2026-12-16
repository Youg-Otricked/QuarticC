class C {
    int x = 0;
    int y = 2;
    C() {
    }
};
struct S {
    int i = 1;
};
int main() {
    C c;
    S s;
    c = C{};
    s = S{};
    c = C{y: 0};
    return c.y;
}
