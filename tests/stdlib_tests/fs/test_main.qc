namespace Exported {
    #include <Filesystem, file.qc>
}
int main() {
    Filesystem::OutputStream hello = Filesystem::OutputStream("hello.txt");
    hello.write("hello, world!\n");
    hello.close();
    return 0;
}
