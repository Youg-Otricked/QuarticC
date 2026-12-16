const Err = error{Fail};
fn getOpt(ok: bool) ?i32 {
    return if (ok) 10 else null;
}
fn getRes(ok: bool) Err!i32 {
    return if (ok) 20 else Err.Fail;
}
pub fn testIfExprs(flag: bool) i32 {
    const a = if (flag) 1 else 2;
    const b = if (getOpt(flag)) |val| val + 5 else 0;
    var opt: ?i32 = 30;
    const c: i32 = if (opt) |*ptr| ptr.* else 0;
    const d: i32 = if (getRes(flag)) |ok| ok else |err| if (err == Err.Fail) -1 else -2;
    return a + b + c + d;
}
fn main() i32 {
    return testIfExprs(false);
}
