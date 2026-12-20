bitset Packet : ai128u_t {
    byte version;
    byte flags : 4;
    byte reserved : 3;
    bool enabled = true;
    byte data[8];
    i32u_t checksum = 0;
    void reset();
    i32u_t, ai64u_t calculate<T>(T value);
}
int main() {
    Packet p = Packet{123y, 7y, 7y, false};
    return (p.reserved - 7y as int);
}
