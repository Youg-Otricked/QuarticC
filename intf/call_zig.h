#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Error Error;
typedef struct {
    const uint8_t* ptr;
    size_t len;
} Slice;
Error* make_translate_error(Slice details);
void destroy_error(Error* err);
#ifdef __cplusplus
}
#endif
