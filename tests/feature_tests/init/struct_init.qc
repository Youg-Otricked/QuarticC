class C {
    C() {
    }
    int add() { return 2; }
    virtual int virt() {
        return 2;
    }
    int x;
    int y;
}
int main() {
    C c = C{x: 123, y: 2};
    return c.add() - c.virt();
}
