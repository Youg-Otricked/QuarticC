fn main() i32 {
    defer {
        2 + 2;
    }
    errdefer {
        3 + 3;
    }
    return 0;
}
