namespace Exported {
    #include <IO, std/io.hqc>
}
enum Enum {
    Field;
}
int main() {
    IO::qout("%s", `tag_name(Enum.Field));
    return 0;
}
