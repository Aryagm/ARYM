/* Replaces <immintrin.h> in a build-time copy of fpnge.cc so the SSE4.1 + PCLMUL
   code path compiles on arm64 via SIMDe (translated to NEON / scalar). */
#define SIMDE_ENABLE_NATIVE_ALIASES
#include <simde/x86/sse4.1.h>
#include <simde/x86/clmul.h>
