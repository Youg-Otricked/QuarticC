const Pair = struct {
    a: u8,
    b: i32,
};
fn compute(p: Pair) i32 {
    const ptr = &p;
    const wrap_sum: u8 = ptr.*.a +% 10;
    const sat_sub: u8 = wrap_sum -| 50;
    const shifted: i32 = (ptr.*.b << 2) >> 1;
    var acc: i32 = -shifted;
    acc +%= -%5;
    const ok: bool = !(acc == 0) and (sat_sub <= 255) or (ptr.*.b != 0);
    _ = ok;
    return acc + sat_sub;
}
pub fn main() u8 {
    var p = Pair{ .a = 250, .b = 12 };
    const res = compute(p);
    _ = res;
    p.a *%= 2;
    p.b >>= 1;
    return p.a;
}
