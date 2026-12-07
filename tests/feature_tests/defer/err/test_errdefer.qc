type MySecondError = bool | double;
MySecondError err() {
    errdefer {
        `write(1, "worked");
    }
    return 1.0;
}
int main() {
    err();
    return 0;
}

