enum U {
    OK(int);
}
int main() {
    U u = U.OK(123);
    u.OK -= 123;
    int x = u.OK;
    return x;
}
