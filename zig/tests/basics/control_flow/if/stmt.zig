const MyError = error{ Failed, OutOfBounds };
fn getOpt(ok: bool) ?i32 {
    if (ok) return 42 else return null;
}
fn getRes(ok: bool) MyError!i32 {
    if (ok) return 100 else return MyError.Failed;
}
pub fn exerciseAllIfs(flag: bool) i32 {
    var total: i32 = 0;
    if (flag) {
        total += 1;
    }
    if (total > 10) {
        total -= 5;
    } else if (total > 0) {
        total += 5;
    } else {
        total = 0;
    }
    if (getOpt(flag)) |val| {
        total += val;
    } else {
        total -= 1;
    }
    var mutable_opt: ?i32 = 10;
    if (mutable_opt) |*ptr| {
        ptr.* += 20;
    }
    total += mutable_opt orelse 0;
    if (getRes(flag)) |ok_val| {
        total += ok_val;
    } else |err| {
        if (err == MyError.Failed) {
            total -= 10;
        }
    }
    if (getRes(!flag)) |_| {} else |err| {
        _ = err;
        total += 1;
    }
    return total;
}
fn main() i32 {
    return exerciseAllIfs(true);
}
