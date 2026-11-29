namespace Exported {
    #include <IO, std/io.hqc>
}
int main() {
    addr_t u_val = 4294967295a;
    if (!(u_val > 5a)) {
        IO::qout("FAIL: unsigned comparison\n");
        return 1;
    }
    int s_div = -10 / 2;
    addr_t u_div = 10a / 2a;
    if (s_div != -5 || u_div != 5a) {
        IO::qout("FAIL: division\n");
        return 2;
    }
    double d = u_val as double;
    if (d < 0.0) {
        IO::qout("FAIL: unsigned to float conversion\n");
        return 3;
    }
    byte b = 10y;
    int res = true ? (b as int) : 2000;
    if (res != 10) {
        IO::qout("FAIL: ternary casting\n");
        return 4;
    }
    IO::qout("All signed/unsigned checks passed!\n");
    return 0;
}
