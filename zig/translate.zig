//! Dear the zig gods, This is probably the trashiest most garbage zig ever. I'm a C++ dev, forgive me.
const std = @import("std");
pub const Error = opaque {};
pub const Slice = extern struct {
    ptr: [*]const u8,
    len: usize,
    pub fn from(s: []const u8) Slice {
        return .{ .ptr = s.ptr, .len = s.len };
    }
    pub fn toSlice(self: Slice) []const u8 {
        return self.ptr[0..self.len];
    }
};
const Decl = struct {
    node: std.zig.Ast.Node.Index,
    is_pub: bool,
};
pub const ZigTranslateCtx = extern struct {
    header: Slice,
    errors_ptr: [*]*Error,
    errors_len: usize,
    pub fn errors(self: *const ZigTranslateCtx) []*Error {
        return self.errors_ptr[0..self.errors_len];
    }
};
pub const ConstVal = union(enum) {
    int: i128,
    float: f64,
    bool: bool,
    string: []const u8,
    type_node: std.zig.Ast.Node.Index,
    unknown,
};
const FieldDefault = struct { name: []const u8, value: []const u8 };
const Translator = struct {
    allocator: std.mem.Allocator,
    tree: *const std.zig.Ast,
    out: *std.ArrayList(u8),
    errors: *std.ArrayList(*Error),
    indent: u32 = 0,
    decls: std.StringHashMapUnmanaged(Decl) = .empty,
    const_cache: std.AutoHashMapUnmanaged(std.zig.Ast.Node.Index, ConstVal) = .empty,
    includes: std.StringArrayHashMapUnmanaged(void) = .empty,
    type_decls: std.ArrayList(u8) = .empty,
    type_params: std.StringHashMapUnmanaged(void) = .empty,
    error_types: std.StringHashMapUnmanaged([]const u8) = .empty,
    error_sets: std.StringHashMapUnmanaged([]const u8) = .empty,
    error_set_counter: u32 = 0,
    error_codes: std.AutoHashMapUnmanaged(u32, []const u8) = .empty,
    error_unions: std.StringHashMapUnmanaged([]const u8) = .empty,
    error_union_ok_types: std.StringHashMapUnmanaged([]const u8) = .empty,
    error_union_counter: u32 = 0,
    emit_private: bool = false,
    in_class: bool = false,
    field_defaults: std.ArrayList(FieldDefault) = .empty,
    protos: std.ArrayList(u8) = .empty,
    type_forward_decls: std.ArrayList(u8) = .empty,
    current_return_type: []const u8 = "",
    container_name: []const u8 = "",
    var_types: std.StringHashMapUnmanaged([]const u8) = .empty,
    fn addInclude(t: *Translator, line: []const u8) !void {
        try t.includes.put(t.allocator, line, {});
    }
    pub fn fail(self: *Translator, node: std.zig.Ast.Node.Index, comptime fmt: []const u8, args: anytype) error{ OutOfMemory, Unsupported } {
        const loc = self.tree.tokenLocation(0, self.tree.nodeMainToken(node));
        const msg = std.fmt.allocPrint(self.allocator, fmt, args) catch return error.OutOfMemory;
        const details = std.fmt.allocPrint(self.allocator, "{d}:{d}: {s}", .{ loc.line + 1, loc.column + 1, msg }) catch return error.OutOfMemory;
        report_translate_error(self.allocator, self.errors, details) catch return error.OutOfMemory;
        return error.Unsupported;
    }
    fn ident(t: *Translator, node: std.zig.Ast.Node.Index) []const u8 {
        return stripAt(t.tree.tokenSlice(t.tree.nodeMainToken(node)));
    }
    fn fnProtoNode(t: *Translator, node: std.zig.Ast.Node.Index) ?std.zig.Ast.Node.Index {
        return switch (t.tree.nodeTag(node)) {
            .fn_decl => t.tree.nodeData(node).node_and_node[0],
            .fn_proto, .fn_proto_simple, .fn_proto_multi, .fn_proto_one => node,
            else => null,
        };
    }
};
fn getReturnType(t: *Translator, function_name: []const u8) []const u8 {
    if (t.decls.get(function_name)) |decl| {
        const proto = t.fnProtoNode(decl.node);
        if (proto != null) {
            var buf: [1]std.zig.Ast.Node.Index = undefined;
            const full_proto = t.tree.fullFnProto(&buf, proto.?).?;
            const unwrapped = full_proto.ast.return_type.unwrap();
            if (unwrapped != null) return translate_type(t, unwrapped.?) catch "";
            return "";
        }
        return "";
    }
    return "";
}
fn stripAt(str: []const u8) []const u8 {
    if (str.len >= 3 and str[0] == '@' and str[1] == '"') return str[2 .. str.len - 1];
    return str;
}
const standalone = true;
const host = struct {
    extern "c" fn make_zig_translate_error(details: Slice) *Error;
    extern "c" fn destroy_error(err: *Error) void;
};
pub fn main(init: std.process.Init) !void {
    const allocator = init.arena.allocator();
    const argv: []const [:0]const u8 = try init.minimal.args.toSlice(allocator);
    if (argv.len < 2) {
        std.debug.print("usage: {s} file.zig\n", .{argv[0]});
        return error.BadUsage;
    }
    var arena_state: std.heap.ArenaAllocator = .init(std.heap.page_allocator);
    defer arena_state.deinit();
    const alloc = arena_state.allocator();
    const io = std.Io.Threaded.global_single_threaded.io();
    const source = try std.Io.Dir.cwd().readFileAllocOptions(io, argv[1], alloc, .unlimited, .of(u8), 0);
    const tree = try std.zig.Ast.parse(alloc, source, .{});
    if (tree.errors.len != 0) {
        for (tree.errors) |err| {
            const loc = tree.tokenLocation(0, err.token);
            std.debug.print("parse error at {d}:{d}: {s}\n", .{ loc.line + 1, loc.column + 1, @tagName(err.tag) });
        }
        return error.ParseFailed;
    }
    var output: std.ArrayList(u8) = .empty;
    var errors_list: std.ArrayList(*Error) = .empty;
    var translator: Translator = .{ .allocator = alloc, .tree = &tree, .out = &output, .errors = &errors_list, .emit_private = true };
    try translate_root(&translator);
    var buf: std.ArrayList(u8) = .empty;
    for (translator.includes.keys()) |line| {
        try buf.appendSlice(alloc, line);
        try buf.append(alloc, '\n');
    }
    if (translator.includes.count() > 0) try buf.append(alloc, '\n');
    try buf.appendSlice(alloc, translator.type_forward_decls.items);
    try buf.appendSlice(alloc, translator.type_decls.items);
    try buf.appendSlice(alloc, translator.protos.items);
    try buf.appendSlice(alloc, output.items);
    var rest = buf.items;
    while (rest.len > 0) {
        const n = std.c.write(1, rest.ptr, rest.len);
        if (n <= 0) return;
        rest = rest[@intCast(n)..];
    }
}
fn report_translate_error(
    allocator: std.mem.Allocator,
    errors: *std.ArrayList(*Error),
    details: []const u8,
) !void {
    if (standalone) {
        std.debug.print("error: {s}\n", .{details});
        return;
    }
    const err_ptr = host.make_zig_translate_error(Slice.from(details));
    errdefer host.destroy_error(err_ptr);
    try errors.append(allocator, err_ptr);
}
var arena: std.heap.ArenaAllocator = .init(std.heap.smp_allocator);
export fn cleanup() void {
    arena.deinit();
    arena = .init(std.heap.smp_allocator);
}
pub export fn translate(ctx: *ZigTranslateCtx) bool {
    const allocator = arena.allocator();
    const io = std.Io.Threaded.global_single_threaded.io();
    const source = std.Io.Dir.cwd().readFileAllocOptions(io, ctx.header.toSlice(), allocator, .unlimited, .of(u8), 0) catch return false;
    const tree = std.zig.Ast.parse(allocator, source, .{}) catch return false;
    var output: std.ArrayList(u8) = .empty;
    var errors_list: std.ArrayList(*Error) = .empty;
    errors_list.appendSlice(allocator, ctx.errors()) catch return false;
    var translator: Translator = .{ .allocator = allocator, .tree = &tree, .out = &output, .errors = &errors_list };
    if (tree.errors.len != 0) {
        for (tree.errors) |err| {
            const loc = tree.tokenLocation(0, err.token);
            std.debug.print("error at {d}:{d}: ", .{ loc.line + 1, loc.column + 1 });
            var buf: [64]u8 = undefined;
            const stderr = std.debug.lockStderr(&buf);
            defer std.debug.unlockStderr();
            tree.renderError(err, &stderr.file_writer.interface) catch return false;
            stderr.file_writer.interface.writeByte('\n') catch return false;
        }
        return false;
    }
    translate_root(&translator) catch return false;
    ctx.errors_ptr = errors_list.items.ptr;
    ctx.errors_len = errors_list.items.len;
    return errors_list.items.len == 0;
}
fn collect_decls(t: *Translator) !void {
    for (t.tree.rootDecls()) |node| {
        if (t.tree.fullVarDecl(node)) |var_decl| {
            const name = stripAt(t.tree.tokenSlice(var_decl.ast.mut_token + 1));
            try t.decls.put(t.allocator, name, .{
                .node = node,
                .is_pub = var_decl.visib_token != null,
            });
            const ty_node = var_decl.ast.type_node.unwrap();
            if (ty_node != null) {
                const ty = try translate_type(t, ty_node.?);
                try t.var_types.put(t.allocator, name, ty);
            }
        } else if (t.fnProtoNode(node)) |proto| {
            var buf: [1]std.zig.Ast.Node.Index = undefined;
            const full_proto = t.tree.fullFnProto(&buf, proto) orelse continue;
            const name_tok = full_proto.name_token orelse continue;
            try t.decls.put(t.allocator, stripAt(t.tree.tokenSlice(name_tok)), .{
                .node = node,
                .is_pub = full_proto.visib_token != null,
            });
        }
    }
}
fn containerNodeOf(t: *Translator, ty: []const u8) ?std.zig.Ast.Node.Index {
    const var_decl = t.tree.fullVarDecl((t.decls.get(ty) orelse return null).node) orelse return null;
    const init = var_decl.ast.init_node.unwrap() orelse return null;
    return if (isContainer(t, init)) init else null;
}
fn translate_root(t: *Translator) anyerror!void {
    try collect_decls(t);
    for (t.tree.rootDecls()) |decl| {
        translate_decl(t, decl, null) catch |err| switch (err) {
            error.Unsupported => {},
            else => return err,
        };
    }
}
fn translate_decl(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    switch (t.tree.nodeTag(node)) {
        .global_var_decl, .local_var_decl, .simple_var_decl, .aligned_var_decl => {
            try translate_var_decl(t, node, out_text);
        },
        .fn_decl, .fn_proto, .fn_proto_simple, .fn_proto_multi, .fn_proto_one => try translate_fn_decl(t, node, out_text),
        .test_decl => {},
        .@"comptime" => try translate_comptime(t, node, out_text),
        else => return t.fail(node, "unsupported top-level node: {s}", .{@tagName(t.tree.nodeTag(node))}),
    }
}
const Expr = struct {
    text: []const u8,
    ty: ?[]const u8,
};
fn translate_stmt(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    switch (t.tree.nodeTag(node)) {
        .@"defer" => return translate_defer(t, node, out_text),
        .@"errdefer" => return translate_errdefer(t, node, out_text),
        .@"return" => return translate_return(t, node, out_text),
        .@"continue" => return translate_continue(t, node, out_text),
        .@"break" => return translate_break(t, node, out_text),
        .simple_var_decl, .global_var_decl, .local_var_decl, .aligned_var_decl => try translate_var_decl(t, node, out_text),
        .block, .block_semicolon, .block_two, .block_two_semicolon => return translate_block(t, node, out_text),
        .@"if", .if_simple => return translate_if(t, node, out_text),
        .@"while", .while_simple => return translate_while(t, node, out_text),
        else => {
            try out.print(t.allocator, "{s};\n", .{(try translate_expr(t, node, null)).text});
        },
    }
}
fn getFunctionReturnType(t: *Translator, node: std.zig.Ast.Node.Index) ?[]const u8 {
    switch (t.tree.nodeTag(node)) {
        .identifier => {
            return getReturnType(t, t.ident(node));
        },
        else => return null,
    }
}
fn ptrType(t: *Translator, is_const: bool, child: []const u8) ![]const u8 {
    return std.fmt.allocPrint(t.allocator, "{s}{s}*", .{ if (is_const) "const " else "", child });
}
fn isContainer(t: *Translator, node: std.zig.Ast.Node.Index) bool {
    var buf: [2]std.zig.Ast.Node.Index = undefined;
    return t.tree.fullContainerDecl(&buf, node) != null;
}
fn isTypeExpr(t: *Translator, node: std.zig.Ast.Node.Index, depth: u32) bool {
    if (depth > 32) return false;
    switch (t.tree.nodeTag(node)) {
        .ptr_type_aligned,
        .ptr_type_sentinel,
        .ptr_type,
        .ptr_type_bit_range,
        .array_type,
        .array_type_sentinel,
        .optional_type,
        .error_set_decl,
        .merge_error_sets,
        .error_union,
        .fn_proto,
        .fn_proto_simple,
        .fn_proto_multi,
        .fn_proto_one,
        => return true,
        .identifier => {
            const name = t.ident(node);
            if (parseIntType(name) != null) return true;
            const primitives = [_][]const u8{
                "bool",   "void",    "noreturn",   "anyopaque",   "anyerror",     "type",
                "usize",  "isize",   "f16",        "f32",         "f64",          "f80",
                "f128",   "c_char",  "c_short",    "c_ushort",    "c_int",        "c_uint",
                "c_long", "c_ulong", "c_longlong", "c_ulonglong", "c_longdouble",
            };
            for (primitives) |primitive| if (std.mem.eql(u8, primitive, name)) return true;
            if (t.decls.get(name)) |decl| {
                const init = (t.tree.fullVarDecl(decl.node) orelse return false).ast.init_node.unwrap() orelse return false;
                return isContainer(t, init) or isTypeExpr(t, init, depth + 1);
            }
            return false;
        },
        else => return isContainer(t, node),
    }
}
fn strLess(_: void, lhs: []const u8, rhs: []const u8) bool {
    return std.mem.lessThan(u8, lhs, rhs);
}
fn errorCode(t: *Translator, node: std.zig.Ast.Node.Index, name: []const u8) !u32 {
    var code: u32 = @truncate(std.hash.Wyhash.hash(0, name));
    if (code == code) code = 1;
    const gop = try t.error_codes.getOrPut(t.allocator, code);
    if (gop.found_existing and !std.mem.eql(u8, gop.value_ptr.*, name)) return t.fail(node, "error code collision: {s} vs {s}", .{ name, gop.value_ptr.* });
    gop.value_ptr.* = name;
    return code;
}
fn parseIntType(name: []const u8) ?struct { signed: bool, bits: u16 } {
    if (name.len < 2) return null;
    const signed = switch (name[0]) {
        'i' => true,
        'u' => false,
        else => return null,
    };
    for (name[1..]) |char| if (!std.ascii.isDigit(char)) return null;
    if (name.len > 2 and name[1] == '0') return null;
    const bits = std.fmt.parseInt(u16, name[1..], 10) catch return null;
    return .{ .signed = signed, .bits = bits };
}
fn lookupFieldType(t: *Translator, struct_name: []const u8, field_name: []const u8) !?[]const u8 {
    const container = containerNodeOf(t, struct_name) orelse return null;
    var buf: [2]std.zig.Ast.Node.Index = undefined;
    const container_decl = t.tree.fullContainerDecl(&buf, container) orelse return null;
    for (container_decl.ast.members) |member| {
        const container_field = t.tree.fullContainerField(member) orelse continue;
        if (!std.mem.eql(u8, stripAt(t.tree.tokenSlice(container_field.ast.main_token)), field_name)) continue;
        const ty_node = container_field.ast.type_expr.unwrap() orelse return null;
        return try translate_type(t, ty_node);
    }
    return null;
}
fn inferExprType(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror!?[]const u8 {
    switch (t.tree.nodeTag(node)) {
        .identifier => {
            return t.var_types.get(t.ident(node));
        },
        .number_literal => {
            const raw = t.tree.tokenSlice(t.tree.nodeMainToken(node));
            const is_float = if (raw.len > 1 and raw[0] == '0' and (raw[1] == 'x' or raw[1] == 'X')) std.mem.indexOfAny(u8, raw, ".pP") != null else std.mem.indexOfAny(u8, raw, ".eE") != null;
            if (is_float) return expected orelse "double";
            return expected orelse "int";
        },
        .char_literal => {
            return "char";
        },
        .string_literal => return "char*",
        .multiline_string_literal => return "char*",
        .unreachable_literal => return null,
        .struct_init_dot_two,
        .struct_init_dot_two_comma,
        .struct_init_dot,
        .struct_init_dot_comma,
        .struct_init_one,
        .struct_init_one_comma,
        .struct_init,
        .struct_init_comma,
        => return blk: {
            var buf: [2]std.zig.Ast.Node.Index = undefined;
            break :blk if (t.tree.fullStructInit(&buf, node).?.ast.type_expr.unwrap()) |ty| try translate_type(t, ty) else expected orelse return t.fail(node, "anonymous struct literal has no known type here", .{});
        },
        .add, .add_wrap, .add_sat, .sub, .sub_wrap, .sub_sat, .mul, .mul_wrap, .mul_sat, .div, .mod, .bit_and, .bit_or, .bit_xor, .shl, .shl_sat, .equal_equal, .bang_equal, .less_than, .greater_than, .less_or_equal, .greater_or_equal, .assign, .assign_add, .assign_add_wrap, .assign_add_sat, .assign_sub, .assign_sub_wrap, .assign_sub_sat, .assign_mul, .assign_mul_wrap, .assign_mul_sat, .assign_div, .assign_mod, .assign_bit_and, .assign_bit_or, .assign_bit_xor, .assign_shl, .assign_shl_sat, .shr, .bool_and, .bool_or, .assign_shr, .negation, .negation_wrap, .bit_not, .bool_not => return expected,
        .address_of => {
            return try std.fmt.allocPrint(t.allocator, "{s}*", .{try inferExprType(t, t.tree.nodeData(node).node, expected) orelse return null});
        },
        .deref => {
            const ty = try inferExprType(t, t.tree.nodeData(node).node, expected) orelse return null;
            return if (ty.len > 0 and ty[ty.len - 1] == '*') ty[0 .. ty.len - 1] else ty;
        },
        .@"try" => {
            return t.error_union_ok_types.get(try inferExprType(t, t.tree.nodeData(node).node, expected) orelse return null);
        },
        .@"orelse" => {
            const lhs, _ = t.tree.nodeData(node).node_and_node;
            const lhs_ty = try inferExprType(t, lhs, expected) orelse return null;
            const start = std.mem.indexOfScalar(u8, lhs_ty, '<') orelse return null;
            const end = std.mem.lastIndexOfScalar(u8, lhs_ty, '>') orelse return null;
            if (start + 1 > end) return null;
            return lhs_ty[start + 1 .. end];
        },
        .@"catch" => {
            const lhs, _ = t.tree.nodeData(node).node_and_node;
            return t.error_union_ok_types.get(try inferExprType(t, lhs, expected) orelse return null);
        },
        .call, .call_comma => {
            const lhs, _ = t.tree.nodeData(node).node_and_extra;
            return getFunctionReturnType(t, lhs);
        },
        .call_one, .call_one_comma => {
            const lhs, _ = t.tree.nodeData(node).node_and_opt_node;
            return getFunctionReturnType(t, lhs);
        },
        .field_access => {
            const lhs, const field_tok = t.tree.nodeData(node).node_and_token;
            const field_name = stripAt(t.tree.tokenSlice(field_tok));
            var lhs_ty = try inferExprType(t, lhs, expected) orelse return null;
            if (std.mem.eql(u8, field_name, "?")) {
                const start = std.mem.indexOfScalar(u8, lhs_ty, '<') orelse return null;
                const end = std.mem.lastIndexOfScalar(u8, lhs_ty, '>') orelse return null;
                if (start + 1 > end) return null;
                return lhs_ty[start + 1 .. end];
            }
            while (lhs_ty.len > 0 and lhs_ty[lhs_ty.len - 1] == '*') {
                lhs_ty = lhs_ty[0 .. lhs_ty.len - 1];
            }
            return (try lookupFieldType(t, lhs_ty, field_name)) orelse expected;
        },
        .array_access => {
            const lhs, _ = t.tree.nodeData(node).node_and_node;
            const lhs_ty = try inferExprType(t, lhs, expected) orelse return null;
            if (std.mem.startsWith(u8, lhs_ty, "Span::Span<") and lhs_ty[lhs_ty.len - 1] == '>') {
                return lhs_ty["Span::Span<".len .. lhs_ty.len - 1];
            }
            if (lhs_ty.len > 0 and lhs_ty[lhs_ty.len - 1] == '*') {
                return lhs_ty[0 .. lhs_ty.len - 1];
            }
            if (lhs_ty.len > 0 and lhs_ty[lhs_ty.len - 1] == ']') {
                if (std.mem.lastIndexOfScalar(u8, lhs_ty, '[')) |open_idx| {
                    return lhs_ty[0..open_idx];
                }
            }
            return expected;
        },
        .grouped_expression => {
            const inner, _ = t.tree.nodeData(node).node_and_token;
            return inferExprType(t, inner, expected);
        },
        .@"if", .if_simple => {
            const full_if = t.tree.fullIf(node) orelse return null;
            var added_var: ?[]const u8 = null;
            var prev_var_ty: ?[]const u8 = null;
            defer if (added_var) |name| {
                if (prev_var_ty) |old| {
                    t.var_types.put(t.allocator, name, old) catch {};
                } else {
                    _ = t.var_types.remove(name);
                }
            };
            const is_err_union = full_if.ast.else_expr.unwrap() != null and t.tree.tokenTag(full_if.else_token + 1) == .pipe;
            const cond_ty = try inferExprType(t, full_if.ast.cond_expr, null);
            if (full_if.payload_token) |payload_tok| {
                const is_ptr_capture = t.tree.tokenTag(payload_tok) == .asterisk;
                const name_tok = if (is_ptr_capture) payload_tok + 1 else payload_tok;
                const cap_name = t.tree.tokenSlice(name_tok);
                if (cond_ty) |payload_ty| {
                    const inner_payload_ty: ?[]const u8 = if (is_err_union) t.error_union_ok_types.get(payload_ty) else if (std.mem.indexOfScalar(u8, payload_ty, '<')) |start| blk: {
                        const end = std.mem.lastIndexOfScalar(u8, payload_ty, '>') orelse break :blk null;
                        if (start + 1 > end) break :blk null;
                        break :blk payload_ty[start + 1 .. end];
                    } else null;
                    if (inner_payload_ty) |unwrapped_ty| {
                        const var_ty = if (is_ptr_capture) try std.fmt.allocPrint(t.allocator, "{s} *", .{unwrapped_ty}) else unwrapped_ty;
                        prev_var_ty = t.var_types.get(cap_name);
                        try t.var_types.put(t.allocator, cap_name, var_ty);
                        added_var = cap_name;
                    }
                }
            }
            const then_node = full_if.ast.then_expr;
            const then_target = switch (t.tree.nodeTag(then_node)) {
                .block, .block_semicolon, .block_two_semicolon, .block_two => blk: {
                    var buf: [2]std.zig.Ast.Node.Index = undefined;
                    const stmts = t.tree.blockStatements(&buf, then_node) orelse break :blk null;
                    if (stmts.len == 0) break :blk null;
                    break :blk stmts[stmts.len - 1];
                },
                else => then_node,
            };
            if (then_target) |target| {
                if (try inferExprType(t, target, expected)) |ty| {
                    if (!std.mem.eql(u8, ty, "void") and !std.mem.eql(u8, ty, "noreturn")) {
                        return ty;
                    }
                }
            }
            if (full_if.ast.else_expr.unwrap()) |else_node| {
                var added_err: ?[]const u8 = null;
                var prev_err_ty: ?[]const u8 = null;
                defer if (added_err) |name| {
                    if (prev_err_ty) |old| {
                        t.var_types.put(t.allocator, name, old) catch {};
                    } else {
                        _ = t.var_types.remove(name);
                    }
                };
                if (is_err_union) {
                    if (cond_ty) |payload_ty| {
                        const extracted_err_ty: ?[]const u8 = if (std.mem.indexOfScalar(u8, payload_ty, '<')) |start| blk: {
                            const end = std.mem.lastIndexOfScalar(u8, payload_ty, '>') orelse break :blk null;
                            if (start + 1 > end) break :blk null;
                            const inner = payload_ty[start + 1 .. end];
                            const comma = std.mem.indexOfScalar(u8, inner, ',') orelse break :blk null;
                            break :blk std.mem.trim(u8, inner[comma + 1 ..], " ");
                        } else if (std.mem.indexOfScalar(u8, payload_ty, '!')) |bang| blk: {
                            break :blk std.mem.trim(u8, payload_ty[0..bang], " ");
                        } else null;
                        if (extracted_err_ty) |err_ty| {
                            const err_name = t.tree.tokenSlice(full_if.error_token.?);
                            prev_err_ty = t.var_types.get(err_name);
                            try t.var_types.put(t.allocator, err_name, err_ty);
                            added_err = err_name;
                        }
                    }
                }
                const else_target = switch (t.tree.nodeTag(else_node)) {
                    .block, .block_semicolon, .block_two_semicolon, .block_two => blk: {
                        var buf: [2]std.zig.Ast.Node.Index = undefined;
                        const stmts = t.tree.blockStatements(&buf, else_node) orelse return "void";
                        if (stmts.len == 0) return "void";
                        break :blk stmts[stmts.len - 1];
                    },
                    else => else_node,
                };
                return try inferExprType(t, else_target, expected);
            }
            return "void";
        },
        .@"while", .while_simple => {
            const full_while = t.tree.fullWhile(node) orelse return null;
            var added_var: ?[]const u8 = null;
            var prev_var_ty: ?[]const u8 = null;
            defer if (added_var) |name| {
                if (prev_var_ty) |old| {
                    t.var_types.put(t.allocator, name, old) catch {};
                } else {
                    _ = t.var_types.remove(name);
                }
            };
            const is_err_union = full_while.ast.else_expr.unwrap() != null and t.tree.tokenTag(full_while.else_token + 1) == .pipe;
            const cond_ty = try inferExprType(t, full_while.ast.cond_expr, null);
            if (full_while.payload_token) |payload_tok| {
                const is_ptr_capture = t.tree.tokenTag(payload_tok) == .asterisk;
                const name_tok = if (is_ptr_capture) payload_tok + 1 else payload_tok;
                const cap_name = t.tree.tokenSlice(name_tok);
                if (cond_ty) |payload_ty| {
                    const inner_payload_ty: ?[]const u8 = if (is_err_union) t.error_union_ok_types.get(payload_ty) else if (std.mem.indexOfScalar(u8, payload_ty, '<')) |start| blk: {
                        const end = std.mem.lastIndexOfScalar(u8, payload_ty, '>') orelse break :blk null;
                        if (start + 1 > end) break :blk null;
                        break :blk payload_ty[start + 1 .. end];
                    } else null;
                    if (inner_payload_ty) |unwrapped_ty| {
                        const var_ty = if (is_ptr_capture) try std.fmt.allocPrint(t.allocator, "{s} *", .{unwrapped_ty}) else unwrapped_ty;
                        prev_var_ty = t.var_types.get(cap_name);
                        try t.var_types.put(t.allocator, cap_name, var_ty);
                        added_var = cap_name;
                    }
                }
            }
            const then_node = full_while.ast.then_expr;
            const then_target = switch (t.tree.nodeTag(then_node)) {
                .block, .block_semicolon, .block_two_semicolon, .block_two => blk: {
                    var buf: [2]std.zig.Ast.Node.Index = undefined;
                    const stmts = t.tree.blockStatements(&buf, then_node) orelse return "void";
                    for (stmts) |stmt| {
                        if (t.tree.nodeTag(stmt) == .@"break") break :blk stmt;
                    }
                    break :blk null;
                },
                else => then_node,
            };
            if (then_target) |target| {
                if (t.tree.nodeTag(target) == .@"break") {
                    if (try inferExprType(t, target, expected)) |ty| {
                        if (!std.mem.eql(u8, ty, "void") and !std.mem.eql(u8, ty, "noreturn")) {
                            return ty;
                        }
                    }
                }
            }
            if (full_while.ast.else_expr.unwrap()) |else_node| {
                var added_err: ?[]const u8 = null;
                var prev_err_ty: ?[]const u8 = null;
                defer if (added_err) |name| {
                    if (prev_err_ty) |old| {
                        t.var_types.put(t.allocator, name, old) catch {};
                    } else {
                        _ = t.var_types.remove(name);
                    }
                };
                if (is_err_union) {
                    if (cond_ty) |payload_ty| {
                        const extracted_err_ty: ?[]const u8 = if (std.mem.indexOfScalar(u8, payload_ty, '<')) |start| blk: {
                            const end = std.mem.lastIndexOfScalar(u8, payload_ty, '>') orelse break :blk null;
                            if (start + 1 > end) break :blk null;
                            const inner = payload_ty[start + 1 .. end];
                            const comma = std.mem.indexOfScalar(u8, inner, ',') orelse break :blk null;
                            break :blk std.mem.trim(u8, inner[comma + 1 ..], " ");
                        } else if (std.mem.indexOfScalar(u8, payload_ty, '!')) |bang| blk: {
                            break :blk std.mem.trim(u8, payload_ty[0..bang], " ");
                        } else null;
                        if (extracted_err_ty) |err_ty| {
                            const err_name = t.tree.tokenSlice(full_while.error_token.?);
                            prev_err_ty = t.var_types.get(err_name);
                            try t.var_types.put(t.allocator, err_name, err_ty);
                            added_err = err_name;
                        }
                    }
                }
                const else_target = switch (t.tree.nodeTag(else_node)) {
                    .block, .block_semicolon, .block_two_semicolon, .block_two => blk: {
                        var buf: [2]std.zig.Ast.Node.Index = undefined;
                        const stmts = t.tree.blockStatements(&buf, else_node) orelse return "void";
                        for (stmts) |stmt| {
                            if (t.tree.nodeTag(stmt) == .@"break") break :blk stmt;
                        }
                        return "void";
                    },
                    else => else_node,
                };
                if (t.tree.nodeTag(else_target) == .@"break") return try inferExprType(t, else_target, expected);
            }
            return "void";
        },
        .@"break" => {
            _, const nde = t.tree.nodeData(node).opt_token_and_opt_node;
            if (nde.unwrap()) |val| return try inferExprType(t, val, expected);
            return "void";
        },
        .builtin_call, .builtin_call_two, .builtin_call_comma, .builtin_call_two_comma => return try get_builtin_type(t, node, expected),
        else => return t.fail(node, "unsupported expression: {s}", .{@tagName(t.tree.nodeTag(node))}),
    }
}
fn translate_expr(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror!Expr {
    const ty = try inferExprType(t, node, expected) orelse expected;
    switch (t.tree.nodeTag(node)) {
        .identifier => {
            const name = t.ident(node);
            return .{ .text = name, .ty = ty };
        },
        .number_literal => {
            const raw = t.tree.tokenSlice(t.tree.nodeMainToken(node));
            const is_hex = raw.len > 1 and raw[0] == '0' and (raw[1] == 'x' or raw[1] == 'X');
            const is_float = if (is_hex) std.mem.indexOfAny(u8, raw, ".pP") != null else std.mem.indexOfAny(u8, raw, ".eE") != null;
            if (is_float and is_hex) {
                var clean: std.ArrayList(u8) = .empty;
                for (raw) |char| if (char != '_') try clean.append(t.allocator, char);
                var text = try std.fmt.allocPrint(t.allocator, "{d}", .{std.fmt.parseFloat(f64, clean.items) catch return t.fail(node, "invalid hex float '{s}'", .{raw})});
                if (std.mem.indexOfScalar(u8, text, '.') == null) text = try std.fmt.allocPrint(t.allocator, "{s}.0", .{text});
                return .{ .text = text, .ty = expected orelse "double" };
            }
            const text = try t.allocator.dupe(u8, raw);
            std.mem.replaceScalar(u8, text, '_', '\'');
            if (is_float) return .{ .text = text, .ty = expected orelse "double" };
            return .{ .text = text, .ty = expected orelse "int" };
        },
        .char_literal => {
            const raw = t.tree.tokenSlice(t.tree.nodeMainToken(node));
            const char = switch (std.zig.string_literal.parseCharLiteral(raw)) {
                .success => |char| char,
                .failure => return t.fail(node, "invalid char literal", .{}),
            };
            if (char < 128 and std.mem.indexOf(u8, raw, "\\u") == null) return .{ .text = raw, .ty = expected };
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{d}", .{char}), .ty = expected };
        }, // handle \u?
        .string_literal => return .{ .text = t.tree.tokenSlice(t.tree.nodeMainToken(node)), .ty = "char*" }, // handle \u?
        .multiline_string_literal => {
            const first, const last = t.tree.nodeData(node).token_and_token;
            var body: std.ArrayList(u8) = .empty;
            var i = first;
            while (i <= last) : (i += 1) {
                if (i != first) try body.append(t.allocator, '\n');
                const line = t.tree.tokenSlice(i)[2..];
                try body.appendSlice(t.allocator, std.mem.trimEnd(u8, line, "\r"));
            }
            var delim: std.ArrayList(u8) = .empty;
            var closer: std.ArrayList(u8) = .empty;
            try delim.appendSlice(t.allocator, "(");
            while (true) {
                closer.clearRetainingCapacity();
                var k = delim.items.len;
                while (k > 0) : (k -= 1) try closer.append(t.allocator, switch (delim.items[k - 1]) {
                    '(' => ')',
                    ')' => '(',
                    '{' => '}',
                    '}' => '{',
                    '[' => ']',
                    ']' => '[',
                    else => |char| char,
                });
                try closer.append(t.allocator, '"');
                if (std.mem.indexOf(u8, body.items, closer.items) == null) break;
                try delim.appendSlice(t.allocator, "{(");
            }
            const text = try std.fmt.allocPrint(t.allocator, "R\"{s}({s}{s}", .{ delim.items, body.items, closer.items });
            return .{ .text = text, .ty = "char*" };
        },
        .unreachable_literal => return .{ .text = "unreachable", .ty = null },
        .struct_init_dot_two,
        .struct_init_dot_two_comma,
        .struct_init_dot,
        .struct_init_dot_comma,
        .struct_init_one,
        .struct_init_one_comma,
        .struct_init,
        .struct_init_comma,
        => return translate_struct_init(t, node, expected),
        .add, .add_wrap, .add_sat, .sub, .sub_wrap, .sub_sat, .mul, .mul_wrap, .mul_sat, .div, .mod, .bit_and, .bit_or, .shl, .shl_sat, .equal_equal, .bang_equal, .less_than, .greater_than, .less_or_equal, .greater_or_equal, .assign, .assign_add, .assign_add_wrap, .assign_add_sat, .assign_sub, .assign_sub_wrap, .assign_sub_sat, .assign_mul, .assign_mul_wrap, .assign_mul_sat, .assign_div, .assign_mod, .assign_bit_and, .assign_bit_or, .assign_shl, .assign_shl_sat => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{s} {s} {s}", .{ (try translate_expr(t, lhs, expected)).text, stripAt(t.tree.tokenSlice(t.tree.nodeMainToken(node))), (try translate_expr(t, rhs, expected)).text }), .ty = expected };
        },
        .bit_xor => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{s} $ {s}", .{ (try translate_expr(t, lhs, expected)).text, (try translate_expr(t, rhs, expected)).text }), .ty = ty };
        },
        .assign_bit_xor => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{s} $= {s}", .{ (try translate_expr(t, lhs, expected)).text, (try translate_expr(t, rhs, expected)).text }), .ty = ty };
        },
        .shr => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{s} |> {s}", .{ (try translate_expr(t, lhs, expected)).text, (try translate_expr(t, rhs, expected)).text }), .ty = ty };
        },
        .bool_and => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{s} && {s}", .{ (try translate_expr(t, lhs, expected)).text, (try translate_expr(t, rhs, expected)).text }), .ty = ty };
        },
        .bool_or => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{s} || {s}", .{ (try translate_expr(t, lhs, expected)).text, (try translate_expr(t, rhs, expected)).text }), .ty = ty };
        },
        .assign_shr => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{s} |>= {s}", .{ (try translate_expr(t, lhs, expected)).text, (try translate_expr(t, rhs, expected)).text }), .ty = ty };
        },
        .negation, .negation_wrap, .bit_not, .bool_not, .address_of => {
            return .{ .text = try std.fmt.allocPrint(t.allocator, "{s}{s}", .{ stripAt(t.tree.tokenSlice(t.tree.nodeMainToken(node))), (try translate_expr(t, t.tree.nodeData(node).node, expected)).text }), .ty = ty };
        },
        .deref => {
            return .{ .text = try std.fmt.allocPrint(t.allocator, "(*({s}))", .{(try translate_expr(t, t.tree.nodeData(node).node, expected)).text}), .ty = ty };
        },
        .@"try" => {
            return .{ .text = try std.fmt.allocPrint(t.allocator, "try {s}", .{(try translate_expr(t, t.tree.nodeData(node).node, expected)).text}), .ty = ty };
        },
        .@"orelse" => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            const lhs_res = try translate_expr(t, lhs, expected);
            const rhs_tag = t.tree.nodeTag(rhs);
            const is_stmt_jump = switch (rhs_tag) {
                .@"return", .@"break", .@"continue" => true,
                else => false,
            };
            if (is_stmt_jump) {
                return .{
                    .text = try std.fmt.allocPrint(t.allocator, "({{ auto _opt = ({s}); if (!_opt.has_value) {{ {s} }} _opt.value(); }})", .{ lhs_res.text, blk: {
                        var out: std.ArrayList(u8) = .empty;
                        try translate_stmt(t, rhs, &out);
                        break :blk out.items;
                    } }),
                    .ty = ty,
                };
            }
            const rhs_res = try translate_expr(t, rhs, expected);
            if (rhs_tag == .unreachable_literal) {
                return .{
                    .text = try std.fmt.allocPrint(t.allocator, "({{ auto _opt = ({s}); if (!_opt.has_value) {{ {s}; }} _opt.value(); }})", .{
                        lhs_res.text,
                        rhs_res.text,
                    }),
                    .ty = ty,
                };
            }
            if (t.tree.nodeTag(lhs) == .identifier) {
                return .{
                    .text = try std.fmt.allocPrint(t.allocator, "(({s}).has_value ? ({s}).value() : ({s}))", .{
                        lhs_res.text,
                        lhs_res.text,
                        rhs_res.text,
                    }),
                    .ty = ty,
                };
            }
            return .{
                .text = try std.fmt.allocPrint(t.allocator, "({{ auto _opt = ({s}); _opt.has_value ? _opt.value() : ({s}); }})", .{
                    lhs_res.text,
                    rhs_res.text,
                }),
                .ty = ty,
            };
        },
        .@"catch" => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            const lhs_res = try translate_expr(t, lhs, expected);
            const main_tok = t.tree.nodeMainToken(node);
            const has_capture = t.tree.tokenTag(main_tok + 1) == .pipe;
            const err_name = if (has_capture) t.tree.tokenSlice(main_tok + 2) else "";
            const rhs_text = blk: {
                var out: std.ArrayList(u8) = .empty;
                try translate_stmt(t, rhs, &out);
                break :blk out.items;
            };
            if (has_capture and !std.mem.eql(u8, err_name, "_")) {
                return .{
                    .text = try std.fmt.allocPrint(t.allocator, "({s} catch ({s}) {s})", .{
                        lhs_res.text,
                        err_name,
                        rhs_text,
                    }),
                    .ty = ty,
                };
            }
            return .{
                .text = try std.fmt.allocPrint(t.allocator, "({s} catch {s})", .{
                    lhs_res.text,
                    rhs_text,
                }),
                .ty = ty,
            };
        },
        .call, .call_comma, .call_one, .call_one_comma => {
            // who knew: a full cal function.
            var buf: [1]std.zig.Ast.Node.Index = undefined;
            const call = t.tree.fullCall(&buf, node) orelse return t.fail(node, "cannot evaluate call", .{});
            var text: std.ArrayList(u8) = .empty;
            try text.print(t.allocator, "{s}(", .{(try translate_expr(t, call.ast.fn_expr, "")).text});
            var first = true;
            for (call.ast.params) |param| {
                try text.print(t.allocator, "{s}{s}", .{ if (first) "" else ", ", (try translate_expr(t, param, "")).text });
                if (first) first = false;
            }
            try text.print(t.allocator, ")", .{});
            return .{ .text = text.items, .ty = ty };
        },
        .field_access => {
            const lhs, const field_tok = t.tree.nodeData(node).node_and_token;
            const field_name = stripAt(t.tree.tokenSlice(field_tok));
            const lhs_res = try translate_expr(t, lhs, expected);
            const lhs_ty = lhs_res.ty orelse (try inferExprType(t, lhs, expected)) orelse "";
            if (std.mem.eql(u8, field_name, "?")) {
                const res_ty = try inferExprType(t, node, expected);
                return .{
                    .text = try std.fmt.allocPrint(t.allocator, "({s}).value()", .{lhs_res.text}),
                    .ty = res_ty,
                };
            }
            var ptr_depth: usize = 0;
            var base_ty = lhs_ty;
            while (base_ty.len > 0 and base_ty[base_ty.len - 1] == '*') {
                ptr_depth += 1;
                base_ty = base_ty[0 .. base_ty.len - 1];
            }
            var access_base = lhs_res.text;
            for (0..ptr_depth) |_| {
                access_base = try std.fmt.allocPrint(t.allocator, "(*({s}))", .{access_base});
            }
            const field_ty = (try lookupFieldType(t, base_ty, field_name)) orelse expected;
            return .{
                .text = try std.fmt.allocPrint(t.allocator, "{s}.{s}", .{ access_base, field_name }),
                .ty = field_ty,
            };
        },
        .array_access => {
            const lhs, const index_node = t.tree.nodeData(node).node_and_node;
            const lhs_res = try translate_expr(t, lhs, expected);
            const idx_res = try translate_expr(t, index_node, expected);
            return .{
                .text = try std.fmt.allocPrint(t.allocator, "{s}[{s}]", .{ lhs_res.text, idx_res.text }),
                .ty = ty,
            };
        },
        .grouped_expression => {
            const inner, _ = t.tree.nodeData(node).node_and_token;
            const res = try translate_expr(t, inner, expected);
            return .{
                .text = try std.fmt.allocPrint(t.allocator, "({s})", .{res.text}),
                .ty = res.ty,
            };
        },
        .@"while", .while_simple => return .{ .text = try translate_while_expression(t, node, (ty orelse return t.fail(node, "cannot translate while with no inferable expression type", .{}))), .ty = ty },
        .@"if", .if_simple => {
            var text: std.ArrayList(u8) = .empty;
            try translate_if_expression(t, node, &text);
            return .{
                .text = text.items,
                .ty = ty,
            };
        },
        .builtin_call, .builtin_call_two, .builtin_call_comma, .builtin_call_two_comma => return .{ .text = try translate_builtin_call(t, node, ty), .ty = ty },
        else => return t.fail(node, "unsupported expression: {s}", .{@tagName(t.tree.nodeTag(node))}),
    }
}
fn translate_type(t: *Translator, node: std.zig.Ast.Node.Index) anyerror![]const u8 {
    switch (t.tree.nodeTag(node)) {
        .identifier => return translate_primitive(t, node, t.ident(node)),
        .optional_type => {
            try t.addInclude("#include <Optional, std/types/optional.hqc>");
            return std.fmt.allocPrint(t.allocator, "Optional::Option<{s}>", .{try translate_type(t, t.tree.nodeData(node).node)});
        },
        .ptr_type_aligned, .ptr_type_sentinel, .ptr_type, .ptr_type_bit_range => {
            const info = t.tree.fullPtrType(node).?;
            if (info.ast.sentinel.unwrap() != null) return t.fail(node, "sentinel pointers unsupported", .{});
            if (info.ast.align_node.unwrap() != null) return t.fail(node, "align() unsupported", .{});
            if (info.volatile_token != null) return t.fail(node, "volatile pointers unsupported", .{});
            if (info.allowzero_token != null) return t.fail(node, "allowzero unsupported", .{});
            const is_const = info.const_token != null;
            const child_node = info.ast.child_type;
            const child = blk: {
                if (t.tree.nodeTag(child_node) == .identifier and
                    std.mem.eql(u8, t.ident(child_node), "anyopaque")) break :blk "void";
                break :blk try translate_type(t, child_node);
            };
            return switch (info.size) {
                .one, .many, .c => ptrType(t, is_const, child),
                .slice => {
                    try t.addInclude("#include <Span, std/collections/span.hqc>");
                    return std.fmt.allocPrint(t.allocator, "Span::Span<{s}>", .{child});
                },
            };
        },
        .array_type => {
            const len_node, const elem_node = t.tree.nodeData(node).node_and_node;
            const elem = try translate_type(t, elem_node);
            const constant = eval_constant(t, len_node);
            if (constant != .int) return t.fail(node, "cannot eval array length", .{});
            return std.fmt.allocPrint(t.allocator, "{s}[{d}]", .{ elem, constant.int });
        },
        .error_union => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            const payload = try translate_type(t, rhs);
            const errs = try error_members(t, lhs);
            if (errs.len == 0) return payload;
            const key = try std.fmt.allocPrint(t.allocator, "{s}|{s}", .{ payload, try std.mem.join(t.allocator, "|", errs) });
            if (t.error_unions.get(key)) |existing| return existing;
            const name = try std.fmt.allocPrint(t.allocator, "__error_union_{d}", .{t.error_union_counter});
            t.error_union_counter += 1;
            try t.type_decls.print(t.allocator, "type {s} = {s}", .{ name, payload });
            for (errs) |err| try t.type_decls.print(t.allocator, " | {s}", .{err});
            try t.type_decls.appendSlice(t.allocator, ";\n");
            try t.error_unions.put(t.allocator, key, name);
            try t.error_union_ok_types.put(t.allocator, name, payload);
            return name;
        },
        else => return t.fail(node, "unsupported type expression: {s}", .{@tagName(t.tree.nodeTag(node))}),
    }
}
fn collect_error_names(
    t: *Translator,
    node: std.zig.Ast.Node.Index,
    out: *std.ArrayList([]const u8),
    depth: u32,
) anyerror!void {
    if (depth > 32) return t.fail(node, "error set alias chain too deep", .{});
    switch (t.tree.nodeTag(node)) {
        .error_set_decl => {
            _, const rbrace = t.tree.nodeData(node).token_and_token;
            var i = t.tree.nodeMainToken(node) + 2;
            while (i < rbrace) : (i += 1) {
                if (t.tree.tokenTag(i) == .identifier) try out.append(t.allocator, stripAt(t.tree.tokenSlice(i)));
            }
        },
        .merge_error_sets => {
            const lhs, const rhs = t.tree.nodeData(node).node_and_node;
            try collect_error_names(t, lhs, out, depth);
            try collect_error_names(t, rhs, out, depth);
        },
        .identifier => {
            const name = t.ident(node);
            if (std.mem.eql(u8, name, "anyerror")) {
                try out.append(t.allocator, "anyerror");
                return;
            }
            const decl = t.tree.fullVarDecl((t.decls.get(name) orelse return t.fail(node, "unknown error set '{s}'", .{name})).node) orelse return t.fail(node, "'{s}' is not an error set", .{name});
            const init = decl.ast.init_node.unwrap() orelse return t.fail(node, "'{s}' has no initializer", .{name});
            try collect_error_names(t, init, out, depth + 1);
        },
        else => return t.fail(node, "unsupported error set expression: {s}", .{@tagName(t.tree.nodeTag(node))}),
    }
}
fn error_struct(t: *Translator, node: std.zig.Ast.Node.Index, name: []const u8) anyerror![]const u8 {
    if (t.error_types.get(name)) |existing| return existing;
    const type_name = try std.fmt.allocPrint(t.allocator, "__error_{s}", .{name});
    if (!std.mem.eql(u8, name, "anyerror")) _ = try errorCode(t, node, name);
    try t.type_forward_decls.print(t.allocator, "struct {s};\n", .{type_name});
    try t.type_decls.print(t.allocator, "struct {s} {{ i32u_t code; }};\n", .{type_name});
    try t.error_types.put(t.allocator, name, type_name);
    return type_name;
}
fn error_members(t: *Translator, node: std.zig.Ast.Node.Index) anyerror![]const []const u8 {
    var names: std.ArrayList([]const u8) = .empty;
    try collect_error_names(t, node, &names, 0);
    std.mem.sort([]const u8, names.items, {}, strLess);
    var n: usize = 0;
    for (names.items) |name| {
        if (n > 0 and std.mem.eql(u8, names.items[n - 1], name)) continue;
        names.items[n] = name;
        n += 1;
    }
    var list = names.items[0..n];
    for (list) |name| if (std.mem.eql(u8, name, "anyerror")) {
        list = list[0..1];
        list[0] = "anyerror";
        break;
    };
    var members: std.ArrayList([]const u8) = .empty;
    for (list) |name| try members.append(t.allocator, try error_struct(t, node, name));
    return members.items;
}
fn translate_error_set(t: *Translator, node: std.zig.Ast.Node.Index) anyerror![]const u8 {
    const members = try error_members(t, node);
    if (members.len == 0) return t.fail(node, "empty error set has no type (E!T with an empty set is just T)", .{});
    if (members.len == 1) return members[0];
    const key = try std.mem.join(t.allocator, "|", members);
    if (t.error_sets.get(key)) |existing| return existing;
    const name = try std.fmt.allocPrint(t.allocator, "__error_set_{d}", .{t.error_set_counter});
    t.error_set_counter += 1;
    try t.type_decls.print(t.allocator, "type {s} = {s};\n", .{ name, key });
    try t.error_sets.put(t.allocator, key, name);
    return name;
}
fn eval_constant(t: *Translator, node: std.zig.Ast.Node.Index) ConstVal {
    switch (t.tree.nodeTag(node)) {
        .number_literal => {
            return .{ .int = std.fmt.parseInt(i128, t.tree.tokenSlice(t.tree.nodeMainToken(node)), 0) catch return .unknown };
        },
        // TODO: .identifier via t.decls + const_cache, .add/.sub/.mul/.shl, @sizeOf
        else => return .unknown,
    }
}
fn translate_primitive(t: *Translator, node: std.zig.Ast.Node.Index, name: []const u8) anyerror![]const u8 {
    if (parseIntType(name)) |int_ty| {
        if (int_ty.bits == 0) return "void";
        if (int_ty.bits > 64) return t.fail(node, "{s}{d} is wider than 64 bits and has no equivalent", .{ if (int_ty.signed) "i" else "u", int_ty.bits });
        if (int_ty.signed) return switch (int_ty.bits) {
            1...8 => "char",
            9...16 => "short int",
            17...32 => "int",
            else => "ai64_t",
        };
        return switch (int_ty.bits) {
            1 => "bool",
            2 => "qbool",
            3...4 => "nibble",
            5...8 => "byte",
            9...16 => "i16u_t",
            17...32 => "i32u_t",
            else => "ai64u_t",
        };
    }
    const primitives = std.StaticStringMap([]const u8).initComptime(.{
        .{ "usize", "addr_t" },
        .{ "isize", "long int" },
        .{ "c_char", "char" },
        .{ "c_short", "short int" },
        .{ "c_ushort", "i16u_t" },
        .{ "c_int", "int" },
        .{ "c_uint", "i32u_t" },
        .{ "c_long", "long int" },
        .{ "c_ulong", "addr_t" },
        .{ "c_longlong", "ai64_t" },
        .{ "c_ulonglong", "ai64u_t" },
        .{ "c_longdouble", "long double" },
        .{ "f32", "float" },
        .{ "f64", "double" },
        .{ "bool", "bool" },
        .{ "void", "void" },
        .{ "noreturn", "void" },
    });
    if (primitives.get(name)) |primitive| return primitive;
    if (std.mem.eql(u8, name, "f16") or std.mem.eql(u8, name, "f80") or std.mem.eql(u8, name, "f128")) return t.fail(node, "{s} has no equivalent (long double is only a double)", .{name});
    if (std.mem.eql(u8, name, "anyopaque")) return t.fail(node, "anyopaque is only valid behind a pointer", .{});
    if (std.mem.eql(u8, name, "type") or std.mem.eql(u8, name, "anytype")) return t.fail(node, "'{s}' is only valid as a generic parameter or return type", .{name});
    if (std.mem.eql(u8, name, "comptime_int") or std.mem.eql(u8, name, "comptime_float")) return t.fail(node, "{s} has no runtime type; needs inference", .{name});
    if (std.mem.eql(u8, name, "anyerror")) return error_struct(t, node, "anyerror");
    if (t.type_params.contains(name)) return name;
    if (t.decls.contains(name)) return name;
    return t.fail(node, "unknown type name '{s}'", .{name});
}
fn translate_var_decl(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    const var_decl = t.tree.fullVarDecl(node).?;
    const name = stripAt(t.tree.tokenSlice(var_decl.ast.mut_token + 1));
    const old_name = t.container_name;
    t.container_name = name;
    defer t.container_name = old_name;
    const is_const = t.tree.tokenTag(var_decl.ast.mut_token) == .keyword_const;
    // Todo: a pub fn whose signature uses a private type will reference an undeclared name.
    if (!t.in_class and var_decl.visib_token == null and !t.emit_private) return;
    if (var_decl.threadlocal_token != null) return t.fail(node, "threadlocal unsupported", .{});
    if (var_decl.comptime_token != null) return t.fail(node, "comptime var unsupported", .{});
    if (var_decl.ast.align_node.unwrap() != null) return t.fail(node, "align() on variables unsupported", .{});
    if (var_decl.ast.section_node.unwrap() != null) return t.fail(node, "linksection unsupported", .{});
    if (var_decl.ast.addrspace_node.unwrap() != null) return t.fail(node, "addrspace unsupported", .{});
    const is_extern = if (var_decl.extern_export_token) |tok| t.tree.tokenTag(tok) == .keyword_extern else false;
    if (is_extern) {
        const ty = try translate_type(t, var_decl.ast.type_node.unwrap() orelse return t.fail(node, "extern variable needs a type", .{}));
        try out.print(t.allocator, "extern: {s} {s}; :extern\n", .{ ty, name });
        try t.var_types.put(t.allocator, name, ty);
        return;
    }
    const init = var_decl.ast.init_node.unwrap() orelse return t.fail(node, "variable '{s}' has no initializer", .{name});
    if (isContainer(t, init)) return translate_container_decl(t, init, name, out_text);
    if (isTypeExpr(t, init, 0)) {
        if (!is_const) return t.fail(node, "'var' holding a type is comptime-only", .{});
        const ty = switch (t.tree.nodeTag(init)) {
            .error_set_decl, .merge_error_sets => try translate_error_set(t, init),
            else => try translate_type(t, init),
        };
        try out.print(t.allocator, "type {s} = {s};\n", .{ name, ty });
        return;
    }
    var ty: []const u8 = undefined;
    var expected: ?[]const u8 = null;
    if (var_decl.ast.type_node.unwrap()) |ty_node| {
        ty = try translate_type(t, ty_node);
        expected = ty;
    }
    if (t.tree.nodeTag(init) == .identifier and std.mem.eql(u8, t.ident(init), "undefined")) {
        const is_ptr = std.mem.endsWith(u8, ty, "*");
        const const_pre = if (is_const and !is_ptr) "const " else "";
        const const_post = if (is_const and is_ptr) " const" else "";
        if (expected == null) {
            return t.fail(node, "can't infer a type for undefined literal initialized variable `{s}`. add an annotation", .{name});
        }
        try out.print(t.allocator, "{s}{s}{s}{s} {s};\n", .{
            if (t.in_class) "static " else "",
            const_pre,
            ty,
            const_post,
            name,
        });
        try t.var_types.put(t.allocator, name, ty);
    } else {
        const expr = try translate_expr(t, init, expected);
        if (expected == null) {
            ty = expr.ty orelse blk: {
                const cv = eval_constant(t, init);
                if (cv == .int) break :blk if (cv.int >= std.math.minInt(i32) and cv.int <= std.math.maxInt(i32)) "int" else "ai64_t";
                return t.fail(node, "can't infer a type for '{s}'; add an annotation", .{name});
            };
        }
        if (t.in_class) try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        const is_ptr = std.mem.endsWith(u8, ty, "*");
        const const_pre = if (is_const and !is_ptr) "const " else "";
        const const_post = if (is_const and is_ptr) " const" else "";
        try out.print(t.allocator, "{s}{s}{s}{s} {s} = {s};\n", .{
            if (t.in_class) "static " else "",
            const_pre,
            ty,
            const_post,
            name,
            expr.text,
        });
        try t.var_types.put(t.allocator, name, ty);
    }
}
fn translate_fn_decl(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    const out = if (out_text != null) out_text.? else t.out;
    const proto, const body = t.tree.nodeData(node).node_and_node;
    var text: std.ArrayList(u8) = .empty;
    var buf: [1]std.zig.Ast.Node.Index = undefined;
    const full_proto = t.tree.fullFnProto(&buf, proto).?;
    if (full_proto.visib_token != null and t.tree.tokenTag(full_proto.visib_token.?) == .keyword_pub) {
        if (!t.in_class and !t.emit_private) {
            return;
        }
    } else if (t.in_class) {
        try text.print(t.allocator, "private ", .{});
    }
    if (full_proto.ast.callconv_expr.unwrap() != null) return t.fail(node, "callconv unsupported", .{});
    if (full_proto.ast.align_expr.unwrap() != null) return t.fail(node, "align() unsupported", .{});
    if (full_proto.ast.section_expr.unwrap() != null) return t.fail(node, "linksection unsupported", .{});
    const bare_bang = t.tree.tokenTag(t.tree.firstToken(full_proto.ast.return_type.unwrap() orelse return t.fail(node, "anonymous func return type", .{})) - 1) == .bang;
    if (bare_bang) return t.fail(node, "inferred error sets not implemented yet", .{});
    try text.print(t.allocator, "{s} {s}(", .{ try translate_type(t, full_proto.ast.return_type.unwrap() orelse return t.fail(node, "anonymous func return type", .{})), stripAt(t.tree.tokenSlice(full_proto.name_token orelse return t.fail(node, "anonymous fn", .{}))) });
    const saved_func_ret = t.current_return_type;
    t.current_return_type = try translate_type(t, full_proto.ast.return_type.unwrap() orelse return t.fail(node, "anonymous func return type", .{}));
    defer t.current_return_type = saved_func_ret;
    var it = full_proto.iterate(t.tree);
    var first = true;
    const old_vars = t.var_types;
    defer t.var_types = old_vars;
    while (it.next()) |param| {
        if (param.anytype_ellipsis3 != null) {
            // i don't know how variadics in zig work. somethign something ABI compatibility.
        } else {
            try text.print(t.allocator, "{s}{s}{s} {s}", .{ if (!first) ", " else "", if (param.comptime_noalias != null and t.tree.tokenTag(param.comptime_noalias.?) == .keyword_noalias) "restrict " else "", if (param.type_expr == null) return t.fail(node, "anytype parameter fn", .{}) else try translate_type(t, param.type_expr.?), stripAt(t.tree.tokenSlice(param.name_token orelse return t.fail(node, "anonymous parameter in normal function", .{}))) });
            if (first) first = false;
            try t.var_types.put(t.allocator, stripAt(t.tree.tokenSlice(param.name_token orelse return t.fail(node, "anonymous parameter in normal Zfunction", .{}))), try translate_type(t, param.type_expr.?));
        }
    }
    try text.print(t.allocator, ")", .{});
    try t.protos.print(t.allocator, "{s};\n", .{text.items});
    try out.print(t.allocator, "{s} ", .{text.items});
    try translate_block(t, body, null);
    try out.append(t.allocator, '\n');
}
fn translate_enum_field(t: *Translator, node: std.zig.Ast.Node.Index, tye: ?[]const u8, out_text: ?*std.ArrayList(u8)) anyerror!void {
    const ty = if (tye != null) tye.? else "int";
    var out = if (out_text != null) out_text.? else t.out;
    const container_field = t.tree.fullContainerField(node).?;
    const name = stripAt(t.tree.tokenSlice(container_field.ast.main_token));
    try out.appendNTimes(t.allocator, ' ', t.indent * 4);
    try out.print(t.allocator, "{s}", .{name});
    if (container_field.ast.value_expr.unwrap()) |value_node| {
        const e = try translate_expr(t, value_node, ty);
        if (t.in_class) try t.field_defaults.append(t.allocator, .{ .name = name, .value = e.text });
        try out.print(t.allocator, " = {s}", .{e.text});
    }
    try out.print(t.allocator, ";\n", .{});
}
fn translate_enum(t: *Translator, container_decl: std.zig.Ast.full.ContainerDecl, index: std.zig.Ast.Node.Index, name: []const u8, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    try t.type_forward_decls.print(t.allocator, "enum {s};\n", .{name});
    try out.print(t.allocator, "enum {s} ", .{name});
    t.indent += 1;
    const enum_type = switch (t.tree.nodeTag(index)) {
        .container_decl_arg, .container_decl_arg_trailing => blk: {
            const enum_ty = try translate_type(t, t.tree.nodeData(index).node_and_extra.@"0");
            try out.print(t.allocator, ": {s} ", .{enum_ty});
            break :blk enum_ty;
        },
        else => "int",
    };
    try out.print(t.allocator, "{{\n", .{});
    for (container_decl.ast.members) |member| {
        switch (t.tree.nodeTag(member)) {
            .container_field, .container_field_init, .container_field_align => try translate_enum_field(t, member, enum_type, out_text),
            else => return t.fail(member, "unsupported container member: {s}", .{@tagName(t.tree.nodeTag(member))}),
        }
    }
    t.indent -= 1;
    try out.print(t.allocator, "}};\n", .{});
}
fn translate_container_decl(t: *Translator, node: std.zig.Ast.Node.Index, name: []const u8, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    var buf: [2]std.zig.Ast.Node.Index = undefined;
    const container_decl = t.tree.fullContainerDecl(&buf, node).?;
    const kind = t.tree.tokenTag(container_decl.ast.main_token);
    if (kind == .keyword_opaque) {
        if (container_decl.ast.members.len != 0) return t.fail(node, "opaque with declarations unsupported", .{});
        try t.type_forward_decls.print(t.allocator, "struct {s};\n", .{name});
        try out.print(t.allocator, "struct {s};\n", .{name});
        return;
    }
    if (kind != .keyword_struct) {
        if (kind == .keyword_enum) return translate_enum(t, container_decl, node, name, out_text);
        return t.fail(node, "only struct and opaque implemented so far", .{});
    }
    var has_decls = false;
    for (container_decl.ast.members) |member| switch (t.tree.nodeTag(member)) {
        .container_field, .container_field_init, .container_field_align, .test_decl => {},
        else => has_decls = true,
    };
    const saved_in_class = t.in_class;
    t.in_class = has_decls;
    defer t.in_class = saved_in_class;
    const saved_defaults = t.field_defaults;
    t.field_defaults = .empty;
    defer t.field_defaults = saved_defaults;
    if (container_decl.layout_token != null and has_decls) return t.fail(node, "extern/packed struct with declarations unsupported", .{});
    try t.type_forward_decls.print(t.allocator, "{s} {s};\n", .{ if (has_decls) "class" else "struct", name });
    try out.print(t.allocator, "{s} {s} {{\n", .{ if (has_decls) "class" else "struct", name });
    t.indent += 1;
    for (container_decl.ast.members) |member| {
        switch (t.tree.nodeTag(member)) {
            .container_field, .container_field_init, .container_field_align => try translate_container_field(t, member, out_text),
            .test_decl => {},
            .simple_var_decl, .global_var_decl, .local_var_decl, .aligned_var_decl => try translate_var_decl(t, member, out_text),
            .fn_decl, .fn_proto, .fn_proto_simple, .fn_proto_multi, .fn_proto_one => try translate_fn_decl(t, member, out_text),
            else => return t.fail(member, "unsupported container member: {s}", .{@tagName(t.tree.nodeTag(member))}),
        }
    }
    if (t.field_defaults.items.len > 0) {
        try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        try out.print(t.allocator, "{s}() {{\n", .{name});
        for (t.field_defaults.items) |field_default| {
            try out.appendNTimes(t.allocator, ' ', (t.indent + 1) * 4);
            try out.print(t.allocator, "{s} = {s};\n", .{ field_default.name, field_default.value });
        }
        try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        try out.print(t.allocator, "}}\n", .{});
    }
    t.indent -= 1;
    try out.print(t.allocator, "}};\n", .{});
}
fn translate_container_field(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    const container_field = t.tree.fullContainerField(node).?;
    if (container_field.comptime_token != null) return t.fail(node, "comptime fields unsupported", .{});
    if (container_field.ast.align_expr.unwrap() != null) return t.fail(node, "align() on fields unsupported", .{});
    if (container_field.ast.tuple_like) return t.fail(node, "tuple fields not implemented yet", .{});
    const name = stripAt(t.tree.tokenSlice(container_field.ast.main_token));
    const ty_node = container_field.ast.type_expr.unwrap() orelse return t.fail(node, "field '{s}' has no type", .{name});
    const ty = try translate_type(t, ty_node);
    try out.appendNTimes(t.allocator, ' ', t.indent * 4);
    try out.print(t.allocator, "{s} {s}", .{ ty, name });
    if (container_field.ast.value_expr.unwrap()) |value_node| {
        const e = try translate_expr(t, value_node, ty);
        if (t.in_class) try t.field_defaults.append(t.allocator, .{ .name = name, .value = e.text });
        try out.print(t.allocator, " = {s}", .{e.text});
    }
    try out.print(t.allocator, ";\n", .{});
}
fn translate_block(t: *Translator, node: std.zig.Ast.Node.Index, text_to: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (text_to != null) text_to.? else t.out;
    try out.print(t.allocator, "{s}\n", .{"{"});
    t.indent += 1;
    defer {
        t.indent -= 1;
    }
    var buf: [2]std.zig.Ast.Node.Index = undefined;
    const block = t.tree.blockStatements(&buf, node).?;
    for (block) |statement| {
        try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        try translate_stmt(t, statement, text_to);
    }
    try out.appendNTimes(t.allocator, ' ', (t.indent - 1) * 4);
    try out.print(t.allocator, "{s}", .{"}"});
}
fn translate_struct_init(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror!Expr {
    var buf: [2]std.zig.Ast.Node.Index = undefined;
    const init = t.tree.fullStructInit(&buf, node).?;
    const ty = if (init.ast.type_expr.unwrap()) |type_expr| try translate_type(t, type_expr) else expected orelse return t.fail(node, "anonymous struct literal has no known type here", .{});
    var text: std.ArrayList(u8) = .empty;
    try text.print(t.allocator, "{s}{{", .{ty});
    const cnode = containerNodeOf(t, ty) orelse return t.fail(node, "can't find the declaration of '{s}' to check its fields", .{ty});
    var cbuf: [2]std.zig.Ast.Node.Index = undefined;
    const container_decl = t.tree.fullContainerDecl(&cbuf, cnode).?;
    var first = true;
    for (init.ast.fields) |field| {
        const fname = stripAt(t.tree.tokenSlice(t.tree.firstToken(field) - 2));
        var fty: ?[]const u8 = null;
        for (container_decl.ast.members) |member| {
            const container_field = t.tree.fullContainerField(member) orelse continue;
            if (!std.mem.eql(u8, stripAt(t.tree.tokenSlice(container_field.ast.main_token)), fname)) continue;
            fty = try translate_type(t, container_field.ast.type_expr.unwrap().?);
            break;
        }
        if (fty == null) return t.fail(field, "'{s}' has no field '{s}'", .{ ty, fname });
        const v = try translate_expr(t, field, fty);
        if (!first) try text.appendSlice(t.allocator, ", ");
        first = false;
        try text.print(t.allocator, "{s}: {s}", .{ fname, v.text });
    }
    try text.append(t.allocator, '}');
    return .{ .text = text.items, .ty = ty };
}
fn translate_if_expression(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    const out = if (out_text != null) out_text.? else t.out;
    const full_if = t.tree.fullIf(node) orelse return t.fail(node, "expected if expression", .{});
    const else_node = full_if.ast.else_expr.unwrap() orelse return t.fail(node, "if expression must have an else branch", .{});
    const id = @backingInt(node);
    if (t.tree.tokenTag(full_if.else_token + 1) == .pipe) {
        var is_ptr_capture = false;
        var capture_name: ?[]const u8 = null;
        if (full_if.payload_token) |payload_tok| {
            is_ptr_capture = t.tree.tokenTag(payload_tok) == .asterisk;
            const name_tok = if (is_ptr_capture) payload_tok + 1 else payload_tok;
            capture_name = t.tree.tokenSlice(name_tok);
        }
        const err_name = t.tree.tokenSlice(full_if.error_token.?);
        const payload_ty = try inferExprType(t, full_if.ast.cond_expr, null) orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
        const inner_payload_ty = t.error_union_ok_types.get(payload_ty) orelse return t.fail(node, "unknown error union {s}", .{payload_ty});
        const expr_ty = (try inferExprType(t, node, null)) orelse return t.fail(node, "cannot infer type of if expression", .{});
        const ok_name = capture_name orelse "_";
        const res_name = try std.fmt.allocPrint(t.allocator, "__format_internal_res_{d}", .{id});
        const merge_label = try std.fmt.allocPrint(t.allocator, "merge_{d}", .{id});
        try out.print(t.allocator, "({{\n", .{});
        t.indent += 1;
        {
            defer t.indent -= 1;
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "{s} {s};\n", .{ expr_ty, res_name });
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "{s}{s}{s} = {s} catch ({s}) {{\n", .{
                inner_payload_ty,
                if (is_ptr_capture) " *" else " ",
                ok_name,
                (try translate_expr(t, full_if.ast.cond_expr, payload_ty)).text,
                err_name,
            });
            t.indent += 1;
            {
                defer t.indent -= 1;
                try out.appendNTimes(t.allocator, ' ', t.indent * 4);
                try out.print(t.allocator, "{s} = {s};\n", .{
                    res_name,
                    (try translate_expr(t, else_node, expr_ty)).text,
                });
                try out.appendNTimes(t.allocator, ' ', t.indent * 4);
                try out.print(t.allocator, "jmp {s};\n", .{merge_label});
            }
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "}};\n", .{});
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "{s} = {s};\n", .{
                res_name,
                (try translate_expr(t, full_if.ast.then_expr, expr_ty)).text,
            });
            try out.print(t.allocator, "\n", .{});
            try out.appendNTimes(t.allocator, ' ', (t.indent - 1) * 4);
            try out.print(t.allocator, "{s}:\n", .{merge_label});
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "{s};\n", .{res_name});
        }
        try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        try out.print(t.allocator, "}})", .{});
        return;
    }
    if (full_if.payload_token) |payload_tok| {
        const is_ptr_capture = t.tree.tokenTag(payload_tok) == .asterisk;
        const capture_name = t.tree.tokenSlice(if (is_ptr_capture) payload_tok + 1 else payload_tok);
        const raw_ty = try inferExprType(t, full_if.ast.cond_expr, null) orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
        const start = std.mem.indexOfScalar(u8, raw_ty, '<') orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
        const end = std.mem.lastIndexOfScalar(u8, raw_ty, '>') orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
        if (start + 1 > end) return t.fail(node, "invalid generic payload type", .{});
        const inner_payload_ty = raw_ty[start + 1 .. end];
        try out.print(t.allocator, "({{\n", .{});
        t.indent += 1;
        {
            defer t.indent -= 1;
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "{s}{s}__format_internal_opt = {s};\n", .{
                raw_ty,
                if (is_ptr_capture) " &" else " ",
                (try translate_expr(t, full_if.ast.cond_expr, raw_ty)).text,
            });
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "__format_internal_opt.has_value ? ({{\n", .{});
            t.indent += 1;
            {
                defer t.indent -= 1;
                try out.appendNTimes(t.allocator, ' ', t.indent * 4);
                try out.print(t.allocator, "{s}{s}{s};\n", .{
                    inner_payload_ty,
                    if (is_ptr_capture) " *" else " ",
                    capture_name,
                });
                try out.appendNTimes(t.allocator, ' ', t.indent * 4);
                try out.print(t.allocator, "__format_internal_opt.safeGet{s}({s});\n", .{
                    if (is_ptr_capture) "Ptr" else "",
                    capture_name,
                });
                try out.appendNTimes(t.allocator, ' ', t.indent * 4);
                try translate_stmt(t, full_if.ast.then_expr, out);
                while (out.items.len > 0 and (out.items[out.items.len - 1] == '\n' or out.items[out.items.len - 1] == ' ')) {
                    _ = out.pop();
                }
                try out.print(t.allocator, "\n", .{});
            }
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "}}) : ({{\n", .{});
            t.indent += 1;
            {
                defer t.indent -= 1;
                try out.appendNTimes(t.allocator, ' ', t.indent * 4);
                try translate_stmt(t, else_node, out);
                while (out.items.len > 0 and (out.items[out.items.len - 1] == '\n' or out.items[out.items.len - 1] == ' ')) {
                    _ = out.pop();
                }
                try out.print(t.allocator, "\n", .{});
            }
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "}});\n", .{});
        }
        try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        try out.print(t.allocator, "}})", .{});
        return;
    }
    try out.print(t.allocator, "({{\n", .{});
    t.indent += 1;
    {
        defer t.indent -= 1;
        try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        try out.print(t.allocator, "({s}) ? ({{\n", .{
            (try translate_expr(t, full_if.ast.cond_expr, null)).text,
        });
        t.indent += 1;
        {
            defer t.indent -= 1;
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try translate_stmt(t, full_if.ast.then_expr, out);
            while (out.items.len > 0 and (out.items[out.items.len - 1] == '\n' or out.items[out.items.len - 1] == ' ')) {
                _ = out.pop();
            }
            try out.print(t.allocator, "\n", .{});
        }
        try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        try out.print(t.allocator, "}}) : ({{\n", .{});
        t.indent += 1;
        {
            defer t.indent -= 1;
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try translate_stmt(t, else_node, out);
            while (out.items.len > 0 and (out.items[out.items.len - 1] == '\n' or out.items[out.items.len - 1] == ' ')) {
                _ = out.pop();
            }
            try out.print(t.allocator, "\n", .{});
        }
        try out.appendNTimes(t.allocator, ' ', t.indent * 4);
        try out.print(t.allocator, "}});\n", .{});
    }
    try out.appendNTimes(t.allocator, ' ', t.indent * 4);
    try out.print(t.allocator, "}})", .{});
}
fn translate_if(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    const out = if (out_text != null) out_text.? else t.out;
    const full_if = t.tree.fullIf(node) orelse return t.fail(node, "expected if node", .{});
    if (full_if.ast.else_expr.unwrap()) |else_node| {
        if (t.tree.tokenTag(full_if.else_token + 1) == .pipe) {
            var is_ptr_capture = false;
            var capture_name: ?[]const u8 = null;
            if (full_if.payload_token) |payload_tok| {
                is_ptr_capture = t.tree.tokenTag(payload_tok) == .asterisk;
                capture_name = t.tree.tokenSlice(if (is_ptr_capture) payload_tok + 1 else payload_tok);
            }
            const err_name = t.tree.tokenSlice(full_if.error_token.?);
            const payload_ty = try inferExprType(t, full_if.ast.cond_expr, null) orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
            const inner_payload_ty = t.error_union_ok_types.get(payload_ty) orelse return t.fail(node, "unknown error union {s}", .{payload_ty});
            const ok_name = capture_name orelse "_";
            const merge_label = try std.fmt.allocPrint(t.allocator, "merge_{d}", .{@backingInt(node)});
            try out.print(t.allocator, "{s}{s}{s} = {s} catch ({s}) {{\n", .{
                inner_payload_ty,
                if (is_ptr_capture) " *" else " ",
                ok_name,
                (try translate_expr(t, full_if.ast.cond_expr, payload_ty)).text,
                err_name,
            });
            t.indent += 1;
            {
                defer t.indent -= 1;
                try out.appendNTimes(t.allocator, ' ', t.indent * 4);
                try translate_stmt(t, else_node, out);
                try out.print(t.allocator, "\n", .{});
                try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            }
            try out.print(t.allocator, "jmp {s};\n", .{.{ .eval = try out.appendNTimes(t.allocator, ' ', (t.indent - 1) * 4), .value = merge_label }.value});
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try out.print(t.allocator, "}}\n", .{});
            try out.appendNTimes(t.allocator, ' ', t.indent * 4);
            try translate_stmt(t, full_if.ast.then_expr, out);
            try out.print(t.allocator, "\n{s}:\n", .{merge_label});
            return;
        }
    }
    var is_ptr_capture = false;
    var capture_name: ?[]const u8 = null;
    if (full_if.payload_token) |payload_name| {
        is_ptr_capture = t.tree.tokenTag(payload_name) == .asterisk;
        capture_name = t.tree.tokenSlice(if (is_ptr_capture) payload_name + 1 else payload_name);
    }
    var payload_ty: ?[]const u8 = null;
    var inner_payload_ty: ?[]const u8 = null;
    if (full_if.payload_token) |_| {
        const raw_ty = try inferExprType(t, full_if.ast.cond_expr, null) orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
        const start = std.mem.indexOfScalar(u8, raw_ty, '<') orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
        const end = std.mem.lastIndexOfScalar(u8, raw_ty, '>') orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
        if (start + 1 > end) return t.fail(node, "invalid generic payload type", .{});
        inner_payload_ty = raw_ty[start + 1 .. end];
        payload_ty = raw_ty;
    }
    try out.print(t.allocator, "if (", .{});
    if (capture_name != null) {
        try out.print(t.allocator, "{s}{s}{s}; {s}.safeGet{s}({s})) ", .{
            inner_payload_ty.?,
            if (is_ptr_capture) " *" else " ",
            capture_name.?,
            (try translate_expr(t, full_if.ast.cond_expr, payload_ty.?)).text,
            if (is_ptr_capture) "Ptr" else "",
            capture_name.?,
        });
    } else {
        try out.print(t.allocator, "{s}) ", .{(try translate_expr(t, full_if.ast.cond_expr, null)).text});
    }
    try translate_stmt(t, full_if.ast.then_expr, out);
    if (full_if.ast.else_expr.unwrap()) |else_node| {
        try out.print(t.allocator, " else ", .{});
        try translate_stmt(t, else_node, out);
    }
    try out.print(t.allocator, "\n", .{});
}
fn translate_return(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    try out.print(t.allocator, "return{s}{s};\n", .{ if (t.tree.nodeData(node).opt_node != .none) " " else "", if (t.tree.nodeData(node).opt_node != .none) (try translate_expr(t, t.tree.nodeData(node).opt_node.unwrap().?, t.current_return_type)).text else "" });
}
fn translate_break(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    _, const expr = t.tree.nodeData(node).opt_token_and_opt_node;
    if (expr.unwrap()) |val| {
        try out.print(t.allocator, "break {s};\n", .{(try translate_expr(t, val, null)).text});
        return;
    }
    try out.print(t.allocator, "break;\n", .{});
} // handle break :[place] [value]
fn translate_continue(t: *Translator, _: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    try out.print(t.allocator, "continue;\n", .{});
} // handle continue :[place]
fn translate_assign_destructure(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    _ = if (out_text != null) out_text.? else t.out;
    _ = node;
    @panic("TODO");
}
fn translate_comptime(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    _ = if (out_text != null) out_text.? else t.out;
    _ = node;
    @panic("TODO");
}
fn translate_while_expression(t: *Translator, node: std.zig.Ast.Node.Index, expected: []const u8) anyerror![]const u8 {
    var out: std.ArrayList(u8) = .empty;
    const full_while = t.tree.fullWhile(node) orelse return t.fail(node, "expected while node", .{});
    if (full_while.inline_token != null or full_while.label_token != null) return t.fail(node, "inline and labeled while loops are not supported", .{});
    if (full_while.error_token) |err| {
        const err_name = t.tree.tokenSlice(err);
        var else_buf: std.ArrayList(u8) = .empty;
        if (full_while.ast.else_expr.unwrap()) |else_expr| {
            try translate_stmt(t, else_expr, &else_buf);
        }
        if (full_while.payload_token) |tok| {
            const name = t.tree.tokenSlice(tok);
            const payload_ty = try inferExprType(t, full_while.ast.cond_expr, null) orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
            const inner_payload_ty = t.error_union_ok_types.get(payload_ty) orelse return t.fail(node, "unknown error union {s}", .{payload_ty});
            try out.print(t.allocator, "for ({s} {s}; ({s} = ({s}) catch ({s}) {{ {s}; break; }}, true); {s}) returning {s} ", .{
                inner_payload_ty,
                name,
                name,
                (try translate_expr(t, full_while.ast.cond_expr, null)).text,
                err_name,
                else_buf.items,
                if (full_while.ast.cont_expr.unwrap()) |cont| (try translate_expr(t, cont, null)).text else "",
                expected,
            });
        } else {
            try out.print(t.allocator, "for (; (({s}) catch ({s}) {{ {s}; break; }}, true); {s}) returning {s} ", .{
                (try translate_expr(t, full_while.ast.cond_expr, null)).text,
                err_name,
                else_buf.items,
                if (full_while.ast.cont_expr.unwrap()) |cont| (try translate_expr(t, cont, null)).text else "",
                expected,
            });
        }
        try translate_stmt(t, full_while.ast.then_expr, &out);
    } else if (full_while.payload_token) |tok| {
        const name = t.tree.tokenSlice(tok);
        const raw_ty = try inferExprType(t, full_while.ast.cond_expr, null) orelse return t.fail(node, "cannot unwrap while expr: cannot find condition type", .{});
        const start = std.mem.indexOfScalar(u8, raw_ty, '<') orelse return t.fail(node, "cannot unwrap while expr: cannot find condition type", .{});
        const end = std.mem.lastIndexOfScalar(u8, raw_ty, '>') orelse return t.fail(node, "cannot unwrap while expr: cannot find condition type", .{});
        if (start + 1 > end) return t.fail(node, "invalid generic payload type", .{});
        const inner_payload_ty = raw_ty[start + 1 .. end];
        var else_suffix: []const u8 = "";
        if (full_while.ast.else_expr.unwrap()) |else_expr| {
            var else_buf: std.ArrayList(u8) = .empty;
            try translate_stmt(t, else_expr, &else_buf);
            else_suffix = try std.fmt.allocPrint(t.allocator, " || ({{ {s}; false; }})", .{else_buf.items});
        }
        try out.print(t.allocator, "for ({s} {s}; ({s}).safeGet({s}){s}; {s}) returning {s} ", .{
            inner_payload_ty,
            name,
            (try translate_expr(t, full_while.ast.cond_expr, null)).text,
            name,
            else_suffix,
            if (full_while.ast.cont_expr.unwrap()) |cont| (try translate_expr(t, cont, null)).text else "",
            expected,
        });
        try translate_stmt(t, full_while.ast.then_expr, &out);
    } else {
        var else_suffix: []const u8 = "";
        if (full_while.ast.else_expr.unwrap()) |else_expr| {
            var else_buf: std.ArrayList(u8) = .empty;
            try translate_stmt(t, else_expr, &else_buf);
            else_suffix = try std.fmt.allocPrint(t.allocator, " || ({{ {s}; false; }})", .{else_buf.items});
        }
        try out.print(t.allocator, "for (; ({s}){s}; {s}) returning {s} ", .{
            (try translate_expr(t, full_while.ast.cond_expr, null)).text,
            else_suffix,
            if (full_while.ast.cont_expr.unwrap()) |cont| (try translate_expr(t, cont, null)).text else "",
            expected,
        });
        try translate_stmt(t, full_while.ast.then_expr, &out);
    }
    try out.print(t.allocator, "({s})\n", .{if (full_while.ast.else_expr.unwrap()) |else_expr| (try translate_expr(t, else_expr, null)).text else "unreachable"});
    return out.items;
} // handle labels, handle it
fn translate_while(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    const full_while = t.tree.fullWhile(node) orelse return t.fail(node, "expected while node", .{});
    if (full_while.inline_token != null or full_while.label_token != null) return t.fail(node, "inline and labeled while loops are not supported", .{});
    if (full_while.error_token) |err| {
        const err_name = t.tree.tokenSlice(err);
        var else_buf: std.ArrayList(u8) = .empty;
        if (full_while.ast.else_expr.unwrap()) |else_expr| {
            try translate_stmt(t, else_expr, &else_buf);
        }
        if (full_while.payload_token) |tok| {
            const name = t.tree.tokenSlice(tok);
            const payload_ty = try inferExprType(t, full_while.ast.cond_expr, null) orelse return t.fail(node, "cannot unwrap if expr: cannot find condition type", .{});
            const inner_payload_ty = t.error_union_ok_types.get(payload_ty) orelse return t.fail(node, "unknown error union {s}", .{payload_ty});
            try out.print(t.allocator, "for ({s} {s}; ({s} = ({s}) catch ({s}) {{ {s}; break; }}, true); {s}) ", .{
                inner_payload_ty,
                name,
                name,
                (try translate_expr(t, full_while.ast.cond_expr, null)).text,
                err_name,
                else_buf.items,
                if (full_while.ast.cont_expr.unwrap()) |cont| (try translate_expr(t, cont, null)).text else "",
            });
        } else {
            try out.print(t.allocator, "for (; (({s}) catch ({s}) {{ {s}; break; }}, true); {s}) ", .{
                (try translate_expr(t, full_while.ast.cond_expr, null)).text,
                err_name,
                else_buf.items,
                if (full_while.ast.cont_expr.unwrap()) |cont| (try translate_expr(t, cont, null)).text else "",
            });
        }
        try translate_stmt(t, full_while.ast.then_expr, out_text);
    } else if (full_while.payload_token) |tok| {
        const name = t.tree.tokenSlice(tok);
        const raw_ty = try inferExprType(t, full_while.ast.cond_expr, null) orelse return t.fail(node, "cannot unwrap while expr: cannot find condition type", .{});
        const start = std.mem.indexOfScalar(u8, raw_ty, '<') orelse return t.fail(node, "cannot unwrap while expr: cannot find condition type", .{});
        const end = std.mem.lastIndexOfScalar(u8, raw_ty, '>') orelse return t.fail(node, "cannot unwrap while expr: cannot find condition type", .{});
        if (start + 1 > end) return t.fail(node, "invalid generic payload type", .{});
        const inner_payload_ty = raw_ty[start + 1 .. end];
        var else_suffix: []const u8 = "";
        if (full_while.ast.else_expr.unwrap()) |else_expr| {
            var else_buf: std.ArrayList(u8) = .empty;
            try translate_stmt(t, else_expr, &else_buf);
            else_suffix = try std.fmt.allocPrint(t.allocator, " || ({{ {s}; false; }})", .{else_buf.items});
        }
        try out.print(t.allocator, "for ({s} {s}; ({s}).safeGet({s}){s}; {s})", .{
            inner_payload_ty,
            name,
            (try translate_expr(t, full_while.ast.cond_expr, null)).text,
            name,
            else_suffix,
            if (full_while.ast.cont_expr.unwrap()) |cont| (try translate_expr(t, cont, null)).text else "",
        });
        try translate_stmt(t, full_while.ast.then_expr, out_text);
    } else {
        var else_suffix: []const u8 = "";
        if (full_while.ast.else_expr.unwrap()) |else_expr| {
            var else_buf: std.ArrayList(u8) = .empty;
            try translate_stmt(t, else_expr, &else_buf);
            else_suffix = try std.fmt.allocPrint(t.allocator, " || ({{ {s}; false; }})", .{else_buf.items});
        }
        try out.print(t.allocator, "for (; ({s}){s}; {s}) ", .{ (try translate_expr(t, full_while.ast.cond_expr, null)).text, else_suffix, if (full_while.ast.cont_expr.unwrap()) |cont| (try translate_expr(t, cont, null)).text else "" });
        try translate_stmt(t, full_while.ast.then_expr, out_text);
    }
    try out.print(t.allocator, "\n", .{});
} // handle labels
fn translate_for(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    _ = if (out_text != null) out_text.? else t.out;
    _ = node;
    @panic("TODO");
}
fn translate_switch(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    _ = if (out_text != null) out_text.? else t.out;
    _ = node;
    @panic("TODO");
}
fn translate_switch_case(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    _ = if (out_text != null) out_text.? else t.out;
    _ = node;
    @panic("TODO");
}
fn translate_defer(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    try out.print(t.allocator, "defer ", .{});
    try translate_stmt(t, t.tree.nodeData(node).node, out);
    try out.print(t.allocator, "\n", .{});
}
fn translate_errdefer(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    var out = if (out_text != null) out_text.? else t.out;
    try out.print(t.allocator, "errdefer ", .{});
    try translate_stmt(t, t.tree.nodeData(node).node, out);
    try out.print(t.allocator, "\n", .{});
}
fn translate_array_init(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    _ = if (out_text != null) out_text.? else t.out;
    _ = node;
    @panic("TODO");
}
fn translate_asm(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    _ = if (out_text != null) out_text.? else t.out;
    _ = node;
    @panic("TODO");
}
fn translate_test_decl(t: *Translator, node: std.zig.Ast.Node.Index, out_text: ?*std.ArrayList(u8)) anyerror!void {
    _ = if (out_text != null) out_text.? else t.out;
    _ = node;
    @panic("TODO");
}
fn translate_label_block_expr(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror![]const u8 {
    _ = t;
    _ = node;
    _ = expected;
    @panic("TODO");
}
fn translate_array_cat(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror![]const u8 {
    _ = t;
    _ = node;
    _ = expected;
    @panic("TODO");
}
fn translate_array_mult(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror![]const u8 {
    _ = t;
    _ = node;
    _ = expected;
    @panic("TODO");
}
fn translate_enum_literal(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror![]const u8 {
    _ = t;
    _ = node;
    _ = expected;
    @panic("TODO");
}

fn translate_error_value(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror![]const u8 {
    _ = t;
    _ = node;
    _ = expected;
    @panic("TODO");
}
fn camelToSnake(allocator: std.mem.Allocator, input: []const u8) ![]u8 {
    var uppers: usize = 0;
    for (input) |c| {
        if (std.ascii.isUpper(c)) uppers += 1;
    }
    const result = try allocator.alloc(u8, input.len + uppers);
    var i: usize = 0;
    for (input) |c| {
        if (std.ascii.isUpper(c)) {
            result[i] = '_';
            result[i + 1] = c + 32;
            i += 2;
        } else {
            result[i] = c;
            i += 1;
        }
    }
    return result;
}
fn get_builtin_type(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror![]const u8 {
    const builtins = enum {
        bitCast,
        intCast,
        floatCast,
        ptrCast,
        truncate,
        errorCast,
        constCast,
        volatileCast,
        intFromFloat,
        floatFromInt,
        intFromEnum,
        enumFromInt,
        intFromBool,
        intFromPtr,
        ptrFromInt,
        intFromError,
        errorFromInt,
        alignCast,
        addrSpaceCast,
        as,
        sizeOf,
        bitSizeOf,
        alignOf,
        offsetOf,
        bitOffsetOf,
        fieldParentPtr,
        TypeOf,
        typeInfo,
        Type,
        typeName,
        This,
        FieldType,
        hasDecl,
        hasField,
        field,
        tagName,
        errorName,
        unionInit,
        Vector,
        abs,
        sqrt,
        sin,
        cos,
        tan,
        exp,
        exp2,
        log,
        log2,
        log10,
        floor,
        ceil,
        trunc,
        round,
        mulAdd,
        min,
        max,
        mod,
        rem,
        divExact,
        divFloor,
        divTrunc,
        clz,
        ctz,
        popCount,
        byteSwap,
        bitReverse,
        shlExact,
        shrExact,
        addWithOverflow,
        subWithOverflow,
        mulWithOverflow,
        shlWithOverflow,
        splat,
        shuffle,
        select,
        reduce,
        memcpy,
        memset,
        memmove,
        atomicLoad,
        atomicStore,
        atomicRmw,
        cmpxchgWeak,
        cmpxchgStrong,
        prefetch,
        compileError,
        compileLog,
        inComptime,
        setEvalBranchQuota,
        setRuntimeSafety,
        setFloatMode,
        branchHint,
        import,
        embedFile,
        panic,
        trap,
        breakpoint,
        src,
        returnAddress,
        frameAddress,
        errorReturnTrace,
        disableInstrumentation,
        call,
        @"extern",
        @"export",
        cInclude,
        cVaStart,
        cVaArg,
        cVaCopy,
        cVaEnd,
        wasmMemorySize,
        wasmMemoryGrow,
        workItemId,
        workGroupId,
        workGroupSize,
    };
    const full = t.tree.tokenSlice(t.tree.nodeMainToken(node));
    const name = full[1..];
    const builtin = std.meta.stringToEnum(builtins, name) orelse return t.fail(node, "unknown builtin @{s}", .{name});
    var buf: [2]std.zig.Ast.Node.Index = undefined;
    const args = t.tree.builtinCallParams(&buf, node) orelse return t.fail(node, "failed to evaluate builtin args", .{});
    try switch (builtin) {
        .intCast, .floatCast, .ptrCast, .truncate, .errorCast, .constCast, .volatileCast, .intFromFloat, .floatFromInt, .intFromEnum, .enumFromInt, .intFromBool, .intFromPtr, .ptrFromInt, .intFromError, .errorFromInt => {
            return expected orelse return t.fail(node, "@{s} needs a known result type", .{name});
        },
        .alignCast => return try inferExprType(t, args[0], expected) orelse expected orelse "",
        .as => return translate_type(t, args[0]),
        .bitCast => return try inferExprType(t, args[0], expected) orelse expected orelse "",
        .addrSpaceCast => return t.fail(node, "@addrSpaceCast: unsupported", .{}),
        .sizeOf => return "addr_t",
        .bitSizeOf => return "addr_t",
        .alignOf, .offsetOf, .bitOffsetOf, .fieldParentPtr => return "addr_t",
        .TypeOf => return "char*",
        .This => return "char*",
        .hasDecl => return "bool",
        .hasField => return "bool",
        .typeName, .FieldType, .tagName, .errorName, .unionInit => return "char*",
        .typeInfo, .Type, .Vector, .field => return t.fail(node, "@{s}: unsupported", .{name}),
        .memcpy, .memset, .memmove => {
            return "void";
        },
        .atomicLoad => return translate_type(t, args[0]),
        .atomicStore => return "void",
        .cmpxchgWeak, .cmpxchgStrong => {
            try t.addInclude("#include <Optional, std/types/optional.hqc>");
            return std.fmt.allocPrint(t.allocator, "Optional::Option<{s}>", .{try translate_type(t, args[0])});
        },
        .atomicRmw => return translate_type(t, args[0]),
        .prefetch => return "int",
        .compileError => return "void",
        .compileLog => return "void",
        .panic => return "void",
        .import => return t.fail(node, "@import: unsupported", .{}),
        .embedFile, .inComptime, .setEvalBranchQuota, .setRuntimeSafety, .setFloatMode, .branchHint, .trap, .breakpoint, .src, .returnAddress, .frameAddress, .errorReturnTrace, .disableInstrumentation => return t.fail(node, "@{s}: unsupported", .{name}),
        .mulAdd => return try translate_type(t, args[0]),
        .abs, .sqrt, .sin, .cos, .tan, .exp, .exp2, .log, .log2, .log10, .floor, .ceil, .trunc, .round, .byteSwap, .bitReverse, .shlExact, .shrExact, .shlWithOverflow => return try inferExprType(t, args[0], expected) orelse expected orelse "",
        .min, .max, .mod, .rem, .divExact, .divFloor, .divTrunc, .clz, .ctz, .popCount, .addWithOverflow, .subWithOverflow, .mulWithOverflow => return try inferExprType(t, args[0], expected) orelse (if (args.len > 1) try inferExprType(t, args[1], expected) else null) orelse expected orelse "",
        .splat, .shuffle, .select, .reduce => return t.fail(node, "@{s}: unsupported", .{name}),
        .cInclude => return "void",
        .call, .@"extern", .@"export", .cVaStart, .cVaArg, .cVaCopy, .cVaEnd, .wasmMemorySize, .wasmMemoryGrow, .workItemId, .workGroupId, .workGroupSize => return t.fail(node, "@{s}: unsupported", .{name}),
    };
    return expected;
}
fn translate_builtin_call(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror![]const u8 {
    var out: std.ArrayList(u8) = .empty;
    const builtins = enum {
        bitCast,
        intCast,
        floatCast,
        ptrCast,
        truncate,
        errorCast,
        constCast,
        volatileCast,
        intFromFloat,
        floatFromInt,
        intFromEnum,
        enumFromInt,
        intFromBool,
        intFromPtr,
        ptrFromInt,
        intFromError,
        errorFromInt,
        alignCast,
        addrSpaceCast,
        as,
        sizeOf,
        bitSizeOf,
        alignOf,
        offsetOf,
        bitOffsetOf,
        fieldParentPtr,
        TypeOf,
        typeInfo,
        Type,
        typeName,
        This,
        FieldType,
        hasDecl,
        hasField,
        field,
        tagName,
        errorName,
        unionInit,
        Vector,
        abs,
        sqrt,
        sin,
        cos,
        tan,
        exp,
        exp2,
        log,
        log2,
        log10,
        floor,
        ceil,
        trunc,
        round,
        mulAdd,
        min,
        max,
        mod,
        rem,
        divExact,
        divFloor,
        divTrunc,
        clz,
        ctz,
        popCount,
        byteSwap,
        bitReverse,
        shlExact,
        shrExact,
        addWithOverflow,
        subWithOverflow,
        mulWithOverflow,
        shlWithOverflow,
        splat,
        shuffle,
        select,
        reduce,
        memcpy,
        memset,
        memmove,
        atomicLoad,
        atomicStore,
        atomicRmw,
        cmpxchgWeak,
        cmpxchgStrong,
        prefetch,
        compileError,
        compileLog,
        inComptime,
        setEvalBranchQuota,
        setRuntimeSafety,
        setFloatMode,
        branchHint,
        import,
        embedFile,
        panic,
        trap,
        breakpoint,
        src,
        returnAddress,
        frameAddress,
        errorReturnTrace,
        disableInstrumentation,
        call,
        @"extern",
        @"export",
        cInclude,
        cVaStart,
        cVaArg,
        cVaCopy,
        cVaEnd,
        wasmMemorySize,
        wasmMemoryGrow,
        workItemId,
        workGroupId,
        workGroupSize,
    };
    const full = t.tree.tokenSlice(t.tree.nodeMainToken(node));
    const name = full[1..];
    const builtin = std.meta.stringToEnum(builtins, name) orelse return t.fail(node, "unknown builtin @{s}", .{name});
    var buf: [2]std.zig.Ast.Node.Index = undefined;
    const args = t.tree.builtinCallParams(&buf, node) orelse return t.fail(node, "failed to evaluate builtin args", .{});
    try switch (builtin) {
        .intCast, .floatCast, .ptrCast, .truncate, .errorCast, .constCast, .volatileCast, .intFromFloat, .floatFromInt, .intFromEnum, .enumFromInt, .intFromBool, .intFromPtr, .ptrFromInt, .intFromError, .errorFromInt => {
            const to = expected orelse return t.fail(node, "@{s} needs a known result type", .{name});
            try out.print(t.allocator, "({s} as {s})", .{ (try translate_expr(t, args[0], null)).text, to });
        },
        .alignCast => return (try translate_expr(t, args[0], expected)).text,
        .as => try out.print(t.allocator, "({s} as {s})", .{ (try translate_expr(t, args[1], null)).text, try translate_type(t, args[0]) }),
        .bitCast => return t.fail(node, "@bitCast: not supported yet", .{}),
        .addrSpaceCast => return t.fail(node, "@addrSpaceCast: unsupported", .{}),
        .sizeOf => try out.print(t.allocator, "(sizeof {s})", .{try translate_type(t, args[0])}),
        .bitSizeOf => try out.print(t.allocator, "(sizeof {s} * 8)", .{try translate_type(t, args[0])}),
        .alignOf, .offsetOf, .bitOffsetOf, .fieldParentPtr => return t.fail(node, "alignment and offset intrinsics are unsupported", .{}),
        .TypeOf => try out.print(t.allocator, "(typeof {s})", .{(try translate_expr(t, args[0], null)).text}),
        .This => try out.print(t.allocator, "{s}", .{t.container_name}),
        .hasDecl => {
            try out.print(t.allocator, "`has_method({s}, {s})", .{ try translate_type(t, args[0]), (try translate_expr(t, args[0], null)).text });
        },
        .hasField => {
            try out.print(t.allocator, "`has_field({s}, {s})", .{ try translate_type(t, args[0]), (try translate_expr(t, args[0], null)).text });
        },
        .typeName, .FieldType, .tagName, .errorName, .unionInit => return t.fail(node, "unsupported intrinsic `@{s}`", .{name}),
        .typeInfo, .Type, .Vector, .field => return t.fail(node, "@{s}: unsupported", .{name}),
        .memcpy, .memset, .memmove => {
            try out.print(t.allocator, "`{s}({s})", .{ name, (try translate_expr(t, args[0], null)).text });
        },
        .atomicLoad => try out.print(t.allocator, "`atomic_load(*({s}))", .{(try translate_expr(t, args[1], null)).text}),
        .atomicStore => try out.print(t.allocator, "`atomic_store(*({s}), {s})", .{ (try translate_expr(t, args[1], null)).text, (try translate_expr(t, args[2], null)).text }),
        .cmpxchgWeak, .cmpxchgStrong => try out.print(t.allocator, "`atomic_cmpxchg(*({s}), {s}, {s})", .{ (try translate_expr(t, args[1], null)).text, (try translate_expr(t, args[2], null)).text, (try translate_expr(t, args[3], null)).text }),
        .atomicRmw => {
            const op_tok = t.tree.nodeMainToken(args[2]);
            const op_name = t.tree.tokenSlice(op_tok);
            const mapped = if (std.mem.eql(u8, op_name, "Xchg")) "`atomic_exchange" else if (std.mem.eql(u8, op_name, "Add")) "`atomic_add" else if (std.mem.eql(u8, op_name, "Sub")) "`atomic_sub" else if (std.mem.eql(u8, op_name, "And")) "`atomic_and" else if (std.mem.eql(u8, op_name, "Or")) "`atomic_or" else if (std.mem.eql(u8, op_name, "Xor")) "`atomic_xor" else if (std.mem.eql(u8, op_name, "Nand")) "`atomic_nand" else if (std.mem.eql(u8, op_name, "Min")) "`atomic_min" else if (std.mem.eql(u8, op_name, "Max")) "`atomic_max" else return t.fail(node, "@atomicRmw(.{s}): unsupported op", .{op_name});
            try out.print(t.allocator, "{s}(*({s}), {s})", .{ mapped, (try translate_expr(t, args[1], null)).text, (try translate_expr(t, args[3], null)).text });
        },
        .prefetch => try out.print(t.allocator, "0", .{}),
        .compileError => try out.print(t.allocator, "`compiler_error({s})", .{(try translate_expr(t, args[0], null)).text}),
        .compileLog => try out.print(t.allocator, "`compiler_note({s})", .{(try translate_expr(t, args[0], null)).text}),
        .panic => try out.print(t.allocator, "panic {s}", .{(try translate_expr(t, args[0], null)).text}),
        .import => return t.fail(node, "@import: unsupported", .{}),
        .embedFile, .inComptime, .setEvalBranchQuota, .setRuntimeSafety, .setFloatMode, .branchHint, .trap, .breakpoint, .src, .returnAddress, .frameAddress, .errorReturnTrace, .disableInstrumentation => return t.fail(node, "@{s}: unsupported", .{name}),
        .abs, .sqrt, .sin, .cos, .tan, .exp, .exp2, .log, .log2, .log10, .floor, .ceil, .trunc, .round, .mulAdd, .min, .max, .mod, .rem, .divExact, .divFloor, .divTrunc, .clz, .ctz, .popCount, .byteSwap, .bitReverse, .shlExact, .shrExact, .addWithOverflow, .subWithOverflow, .mulWithOverflow, .shlWithOverflow => {
            try out.print(t.allocator, "`{s}(", .{try camelToSnake(t.allocator, name)});
            const start_idx: usize = if (builtin == .mulAdd) 1 else 0;
            for (args[start_idx..], 0..) |arg, idx| {
                if (idx > 0) try out.appendSlice(t.allocator, ", ");
                try out.appendSlice(t.allocator, (try translate_expr(t, arg, null)).text);
            }
            try out.append(t.allocator, ')');
        },
        .splat, .shuffle, .select, .reduce => return t.fail(node, "@{s}: unsupported", .{name}),
        .cInclude => t.addInclude(try std.fmt.allocPrint(t.allocator, "#include <{s}>", .{(try translate_expr(t, args[0], null)).text})),
        .call, .@"extern", .@"export", .cVaStart, .cVaArg, .cVaCopy, .cVaEnd, .wasmMemorySize, .wasmMemoryGrow, .workItemId, .workGroupId, .workGroupSize => return t.fail(node, "@{s}: unsupported", .{name}),
    };
    return out.items;
}
fn translate_slice(t: *Translator, node: std.zig.Ast.Node.Index, expected: ?[]const u8) anyerror![]const u8 {
    _ = t;
    _ = node;
    _ = expected;
    @panic("TODO");
}
