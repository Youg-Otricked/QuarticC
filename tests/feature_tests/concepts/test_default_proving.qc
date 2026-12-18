namespace Exported {
    #include <IO, std/io.hqc>
}
concept None {
}
class N {
}
class N2 {
}
void generic<T(proves None:)>() {
    IO::qout("worked");
}
int main() {
    IO::qout("%b", None proved_by N);
    generic<N2>();
    return 0;
}
