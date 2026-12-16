const std = @import("std");
fn createRootModule(b: *std.Build, target: std.Build.ResolvedTarget, optimize: std.builtin.OptimizeMode) *std.Build.Module {
    const mod = b.createModule(.{
        .root_source_file = b.path("translate.zig"),
        .target = target,
        .optimize = optimize,
        .link_libc = true,
    });
    return mod;
}
pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const exe = b.addExecutable(.{
        .name = "translate",
        .root_module = createRootModule(b, target, optimize),
    });
    b.installArtifact(exe);
    const exe_check = b.addExecutable(.{
        .name = "translate",
        .root_module = createRootModule(b, target, optimize),
    });
    const check = b.step("check", "Check if the project compiles");
    check.dependOn(&exe_check.step);
    const install_exe = b.addInstallArtifact(exe, .{
        .dest_dir = .{
            .override = .{
                .custom = "../",
            },
        },
    });
    b.getInstallStep().dependOn(&install_exe.step);
}
