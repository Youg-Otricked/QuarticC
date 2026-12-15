namespace Exported {
    #include <IO, std/io.hqc>   
}
int main() {
    IO::qout("%d", ({IO::qout("I am a statement expression\n"); int x = 12345; x -= 2; x;}));
    return 0;
}
