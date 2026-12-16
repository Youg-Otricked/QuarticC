const WithDecls = struct {
    x: i32,
    pub const default_x = 10;
    pub fn get(self: WithDecls) i32 { return self.x; }
};
const Node = extern struct { next: ?*Node, value: i32 };
const Color = enum { red, green, blue };
const Tagged = enum(u8) { a = 1, b = 2, c = 4 };
const Open = enum(u8) { a, b, _ };
const Raw = extern union { i: i32, f: f32 };
const Variant = union(enum) { int: i32, float: f32, none };
const Handle = opaque {
    pub extern fn destroy(self: *Handle) void;
    pub fn name(_: *Handle) []const u8 { return ""; }
};
