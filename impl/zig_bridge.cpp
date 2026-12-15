#include "zig_bridge.h"
#include "errors.h"
extern "C" {
Error* make_zig_translate_error(Slice details) {
    std::string msg(reinterpret_cast<const char*>(details.ptr), details.len);
    Error* err = new ZigTranslateError(std::move(msg));
    return reinterpret_cast<Error*>(err);
}
void destroy_error(Error* err) {
    delete reinterpret_cast<Error*>(err);
}
}
