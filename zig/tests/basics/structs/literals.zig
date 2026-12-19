const MyStruct = struct { a: i32, b: i32 };
const reordered: MyStruct = .{ .b = 2, .a = 1 };
const bad: MyStruct = .{ .a = 1, .c = 3 };
const nested = struct { inner: MyStruct };
const n: nested = .{ .inner = .{ .a = 1, .b = 2 } };
