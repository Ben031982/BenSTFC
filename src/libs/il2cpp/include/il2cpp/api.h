#pragma once

// The raw IL2CPP runtime API, for the libraries. Mod code goes through the typed bindings instead.

#include <il2cpp-api-types.h>
#include <il2cpp-class-internals.h>
#include <il2cpp-config.h>
#include <il2cpp-object-internals.h>

// Pointers bound at runtime on every platform: on Windows an import of GameAssembly.dll would make version.dll fail
// to load in any other process of its folder (the official launcher's), before the mod could say anything.
extern "C" {
#define DO_API(r, n, p)                                                                                                \
  using n##_t = r(*) p;                                                                                                \
  extern n##_t n;
#define DO_API_NO_RETURN(r, n, p) DO_API(r, n, p)
#include "il2cpp-api-functions.h"
#undef DO_API
#undef DO_API_NO_RETURN
}

namespace il2cpp
{
// Bind the exports from the already loaded GameAssembly image.
void Initialize(void* assembly);
} // namespace il2cpp
