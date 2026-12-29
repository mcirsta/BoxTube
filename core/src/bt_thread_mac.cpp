// macOS gives every thread but the first a 512 KB stack; the JavaScript engine alone may use 768 KB of it
// (adapter_quickjs.cpp) and is run from std::threads all over the core and the app. std::thread takes no stack size, but
// its constructor calls pthread_create from the caller's own code: core/CMakeLists.txt defines that name as
// bt_pthread_create for the core and what links it, which lands here. The memory is only reserved until it is used.
#include <pthread.h>

extern "C" int bt_pthread_create(pthread_t* t, const pthread_attr_t* given, void* (*fn)(void*), void* arg) {
  if (given) return pthread_create(t, given, fn, arg);
  pthread_attr_t a;
  int rc = pthread_attr_init(&a);
  if (rc) return rc;
  pthread_attr_setstacksize(&a, 4u << 20);
  rc = pthread_create(t, &a, fn, arg);
  pthread_attr_destroy(&a);
  return rc;
}
