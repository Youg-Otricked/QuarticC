const Err = error{Done};
fn nextErr(n: *u32) Err!u32 {
    if (n.* >= 3) return Err.Done;
    return n.*;
}
fn nextOpt(n: *u32) ?u32 {
    if (n.* >= 3) return null;
    defer n.* += 1;
    return n.*;
}
pub fn main() void {
    var sum_err: u32 = 0;
    var a: u32 = while (nextErr(&sum_err)) |val| : (sum_err += 1) {
        break val;
    } else |_| 26;
    a = while (nextOpt(&a)) |val| {
        sum_err += val;
    } else 2;
    a = while (a < 3) : (a += 1) {} else 4;
}
