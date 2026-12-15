//! Whether bgfx managed to build a program (labelle-bgfx#171).
//!
//! `bgfx.createProgram` returns a handle before the renderer compiles or links
//! anything: on GL/GLES that happens on the render thread when it processes the
//! create. A program that fails there draws nothing. This reads the outcome,
//! which the fork records in `libs/bgfx/src/program_status.h`.
//!
//! A new program reads `.pending` until the renderer has processed it: in a
//! multithreaded build, until the `bgfx.frame()` after the one that submitted
//! the create has returned; single-threaded (emscripten), until that
//! `bgfx.frame()` has. Only GL/GLES reports `.failed`; every other renderer
//! reports `.ok`. GL compile errors are still `Fatal.InvalidShader` unless
//! `setNonFatalGlShaderErrors(true)` was called before `bgfx.init`; link errors
//! never were fatal.
const bgfx = @import("bgfx");

/// Same values as `bgfx::ProgramStatus::Enum`.
pub const Status = enum(u8) {
    pending = 0,
    ok = 1,
    failed = 2,
};

extern fn zbgfx_getProgramStatus(idx: u16) u8;
extern fn zbgfx_setNonFatalGlShaderErrors(enabled: bool) void;

/// An invalid handle reads `.failed`.
pub fn get(handle: bgfx.ProgramHandle) Status {
    return switch (zbgfx_getProgramStatus(handle.idx)) {
        0 => .pending,
        1 => .ok,
        else => .failed,
    };
}

/// When enabled, a GL/GLES shader that fails to compile is not
/// `Fatal.InvalidShader`: bgfx traces the compiler log and every program built
/// from it reads `.failed`. Disabled by default (upstream behaviour). Call it
/// before `bgfx.init`.
pub fn setNonFatalGlShaderErrors(enabled: bool) void {
    zbgfx_setNonFatalGlShaderErrors(enabled);
}
