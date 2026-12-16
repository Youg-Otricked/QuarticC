namespace Exported {
    #include <IO, std/io.hqc>
}
class C {
    C() explicit {
        IO::qout("explicit constructor ran!\n");
    }
}
int main() {
    C c;
    return 0;
}
