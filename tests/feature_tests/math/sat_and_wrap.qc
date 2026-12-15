namespace Exported {
    #include <IO, std/io.hqc>
}
int main() {
    IO::qout("u8 wrap add (255 +%% 1)   = %b (expected 0)\n", 255y +% 1y);
    IO::qout("u8 wrap sub (0 -%% 1)     = %b (expected 255)\n", 0y -% 1y);
    IO::qout("u8 wrap mul (200 *%% 2)   = %b (expected 144)\n", 200y *% 2y);
    IO::qout("u8 sat add (255 +| 10)   = %b (expected 255)\n", 255y +| 10y);
    IO::qout("u8 sat sub (0 -| 10)     = %b (expected 0)\n", 0y -| 10y);
    IO::qout("u8 sat mul (20 *| 20)    = %b (expected 255)\n", 20y *| 20y);
    return 0;
}
