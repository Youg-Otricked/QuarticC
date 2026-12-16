const Point = extern struct { x: i32, y: i32 };
const Mixed = extern struct {
    a: u8,
    b: c_int,
    c: f32,
    d: *Point,
    e: ?*Point,
    f: [4]u8,
};
const Plain = struct { x: i32, y: i32 };
const Packed = packed struct { a: u4, b: u4 };
//const Defaults = struct { x: i32 = 0, y: i32 = 5 };
const Handle = opaque {};
const Empty = struct {};
//const Anon = struct { inner: struct { a: i32 } };
//const Sentinel = struct { s: [*:0]const u8 };
