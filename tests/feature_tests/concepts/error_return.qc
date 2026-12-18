concept Addable { all_of(Proving p) { p + p; } }
Addable add(); // should error
int main() {
    return 0;
}
