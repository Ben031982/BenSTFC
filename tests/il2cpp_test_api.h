#pragma once

// Lets a test define the IL2CPP exports the library calls, as API(ret, name, params) { body } END_API.

#include <il2cpp/il2cpp.h>

// The library binds the exports at runtime into pointers on every platform; a test sets the pointer.
#define API(ret, name, params) name##_t name = +[] params->ret
#define END_API ;
