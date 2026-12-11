/* mbedTLS threading on Windows (MBEDTLS_THREADING_C + MBEDTLS_THREADING_ALT): slim reader/writer locks and
   condition variables, installed by Http::globalInit (core/src/bt_http.cpp) before curl or mbedTLS is used.
   Each type has the layout of SRWLOCK / CONDITION_VARIABLE (one pointer), so this header needs no windows.h.
   mbedTLS, curl and the core must all be compiled with the same two defines and this folder on the include path:
   the defines change the layout of mbedTLS structures. */
#pragma once
typedef struct { void *ptr; } mbedtls_platform_mutex_t;
typedef struct { void *ptr; } mbedtls_platform_condition_variable_t;
