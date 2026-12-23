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
    var hit_err: bool = false;
    var a: u32 = 0;
    while (nextErr(&a)) |val| : (a += 1) {
        sum_err += val;
    } else |err| {
        if (err == Err.Done) hit_err = true;
    }
    var sum_opt: u32 = 0;
    var opt_else: bool = false;
    var b: u32 = 0;
    while (nextOpt(&b)) |val| {
        sum_opt += val;
    } else {
        opt_else = true;
    }
    var broke_else: bool = false;
    var c: u32 = 0;
    while (nextOpt(&c)) |val| {
        if (val == 1) break;
    } else {
        broke_else = true;
    }
    var d: u32 = 0;
    var bool_else: bool = false;
    while (d < 3) : (d += 1) {} else {
        bool_else = true;
    }
}
