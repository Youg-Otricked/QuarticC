namespace Exported {
    #include <Math, math.qc>
    #include <IO, std/io.hqc>
}
int main() {
    IO::qout("%i", Math::add(123, 321));
    return 0;
}
