#include "ultra/runtime_abi.h"
#include <string.h>
#include <stdio.h>
static int failures;
#define CTEST(x)                                                    \
  do {                                                              \
    if (!(x)) {                                                     \
      fprintf(stderr, "C ABI failure line %d: %s\n", __LINE__, #x); \
      ++failures;                                                   \
    }                                                               \
  } while (0)
struct capture {
  ultra_runtime_handle h;
  int calls, cleanups;
};
static void callback(void* ptr) {
  struct capture* c = ptr;
  ++c->calls;
  CTEST(ultra_runtime_request_stop(c->h) == ULTRA_OK);
}
static void cleanup(void* ptr) { ++((struct capture*)ptr)->cleanups; }
int c_abi_test(void) {
  failures = 0;
  CTEST(ultra_runtime_abi_version() == ULTRA_RUNTIME_ABI_VERSION);
  CTEST(ultra_runtime_check_abi(ULTRA_RUNTIME_ABI_VERSION) == ULTRA_OK);
  CTEST(ultra_runtime_check_abi(0) == ULTRA_INCOMPATIBLE_ABI);
  CTEST(ultra_runtime_check_abi(0x00010001) == ULTRA_INCOMPATIBLE_ABI);
  CTEST(ultra_runtime_check_abi(0x00020000) == ULTRA_INCOMPATIBLE_ABI);
  ultra_runtime_options o = {0};
  o.struct_size = sizeof o;
  o.abi_version = ULTRA_RUNTIME_ABI_VERSION;
  o.app_id = "test.c.abi";
  o.app_id_size = strlen(o.app_id);
  o.workers = 1;
  o.resource_budget = 1024;
  ultra_runtime_handle h = 0, other = 0;
  CTEST(ultra_runtime_create(&o, &h) == ULTRA_OK && h != 0);
  CTEST(ultra_runtime_create(&o, &other) == ULTRA_OK && other != h);
  CTEST(ultra_runtime_initialize(h) == ULTRA_OK);
  CTEST(ultra_runtime_initialize(h) == ULTRA_INVALID_STATE);
  CTEST(ultra_runtime_initialize(other) == ULTRA_OK);
  CTEST(ultra_permission_check(h, 0) == ULTRA_DENIED);
  CTEST(ultra_permission_grant(h, 0) == ULTRA_OK);
  CTEST(ultra_permission_check(other, 0) == ULTRA_DENIED);
  CTEST(ultra_permission_revoke(h, 0) == ULTRA_OK);
  CTEST(ultra_permission_grant(h, 2) == ULTRA_UNSUPPORTED);
  CTEST(ultra_permission_grant(h, 256) == ULTRA_INVALID_ARGUMENT);
  ultra_resource_handle resource = 0;
  uint8_t input[] = {1, 2, 3}, output[8] = {0};
  uint64_t size = 0;
  CTEST(ultra_resource_register(h, input, 3, &resource) == ULTRA_OK);
  CTEST(ultra_resource_read(other, resource, 0, output, 8, &size) == ULTRA_INVALID_HANDLE);
  CTEST(ultra_resource_read(h, resource, 1, output, 8, &size) == ULTRA_OK && size == 2 &&
        output[0] == 2 && output[1] == 3);
  CTEST(ultra_resource_read(h, resource, UINT64_MAX, output, 8, &size) == ULTRA_INVALID_ARGUMENT);
  CTEST(ultra_resource_release(h, resource) == ULTRA_OK);
  CTEST(ultra_resource_release(h, resource) == ULTRA_INVALID_HANDLE);
  struct capture c = {h, 0, 0};
  CTEST(ultra_runtime_post(h, callback, &c, cleanup) == ULTRA_OK);
  CTEST(ultra_runtime_post(h, callback, &c, cleanup) == ULTRA_OK);
  int32_t rc = -1;
  CTEST(ultra_runtime_run(h, &rc) == ULTRA_OK && rc == 0);
  CTEST(c.calls == 1 && c.cleanups == 2);
  CTEST(ultra_runtime_post(h, callback, &c, cleanup) == ULTRA_INVALID_STATE && c.cleanups == 2);
  CTEST(ultra_runtime_initialize(h) == ULTRA_OK);
  CTEST(ultra_runtime_shutdown(h) == ULTRA_OK);
  CTEST(ultra_runtime_destroy(h) == ULTRA_OK);
  CTEST(ultra_runtime_destroy(h) == ULTRA_INVALID_HANDLE);
  CTEST(ultra_runtime_destroy(other) == ULTRA_OK);
  o.struct_size = 4;
  CTEST(ultra_runtime_create(&o, &h) == ULTRA_INVALID_ARGUMENT);
  o.struct_size = sizeof o;
  o.abi_version = 0;
  CTEST(ultra_runtime_create(&o, &h) == ULTRA_INCOMPATIBLE_ABI);
  o.abi_version = ULTRA_RUNTIME_ABI_VERSION;
  o.permission_mask = UINT64_MAX;
  CTEST(ultra_runtime_create(&o, &h) == ULTRA_INVALID_ARGUMENT);
  return failures;
}
