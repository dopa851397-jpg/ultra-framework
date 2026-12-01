/* Ultra bootstrap runtime ABI 1.0. C POD only; see docs/runtime/ABI.md. */
#ifndef ULTRA_RUNTIME_ABI_H
#define ULTRA_RUNTIME_ABI_H
#include <stdint.h>
#if defined(_WIN32)
#define ULTRA_ABI /* Windows binary ABI is not validated yet. */
#else
#define ULTRA_ABI __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define ULTRA_RUNTIME_ABI_VERSION UINT32_C(0x00010000)
typedef uint64_t ultra_runtime_handle;
typedef uint64_t ultra_resource_handle;
typedef int32_t ultra_status;
enum {
  ULTRA_OK = 0,
  ULTRA_INVALID_ARGUMENT = 1,
  ULTRA_INCOMPATIBLE_ABI = 2,
  ULTRA_INVALID_HANDLE = 3,
  ULTRA_WRONG_THREAD = 4,
  ULTRA_INVALID_STATE = 5,
  ULTRA_DENIED = 6,
  ULTRA_UNSUPPORTED = 7,
  ULTRA_OUT_OF_MEMORY = 8,
  ULTRA_QUEUE_CLOSED = 9,
  ULTRA_IO_ERROR = 10,
  ULTRA_INTERNAL_ERROR = 11
};
/* Stable permission numbers, independent of C++ enum layout. Unsupported ones
 * still have identifiers so callers can receive ULTRA_UNSUPPORTED explicitly. */
enum {
  ULTRA_PERMISSION_NETWORK = 0,
  ULTRA_PERMISSION_FILESYSTEM_READ = 1,
  ULTRA_PERMISSION_NOTIFICATIONS = 2,
  ULTRA_PERMISSION_CLIPBOARD = 3,
  ULTRA_PERMISSION_CAMERA_MIC = 4,
  ULTRA_PERMISSION_GEOLOCATION = 5,
  ULTRA_PERMISSION_GPU = 6,
  ULTRA_PERMISSION_LOCAL_STORAGE = 7,
  ULTRA_PERMISSION_COOKIES = 8,
  ULTRA_PERMISSION_INDEXEDDB = 9,
  ULTRA_PERMISSION_FILESYSTEM_WRITE = 10,
  ULTRA_PERMISSION_DOWNLOADS = 11,
  ULTRA_PERMISSION_BACKGROUND_TASKS = 12,
  ULTRA_PERMISSION_NATIVE_WINDOW = 13,
  ULTRA_PERMISSION_EXTERNAL_URL = 14,
  ULTRA_PERMISSION_SYSTEM_APIS = 15,
  ULTRA_PERMISSION_LOCAL_NETWORK = 16,
  ULTRA_PERMISSION_CAMERA = 17,
  ULTRA_PERMISSION_MICROPHONE = 18,
  ULTRA_PERMISSION_AUDIO_OUTPUT = 19,
  ULTRA_PERMISSION_DEVICE_INFO = 20
};
typedef struct ultra_runtime_options {
  uint32_t struct_size;
  uint32_t abi_version;
  const char* app_id;
  uint64_t app_id_size;
  uint32_t workers;
  uint32_t reserved;
  uint64_t memory_budget;
  uint64_t resource_budget;
  uint64_t permission_mask; /* Permission enum ordinals, unknown/unsupported bits rejected */
  const char* filesystem_root;
  uint64_t filesystem_root_size;
} ultra_runtime_options;
typedef void (*ultra_task_fn)(void* userdata);
typedef void (*ultra_cleanup_fn)(void* userdata);
ULTRA_ABI uint32_t ultra_runtime_abi_version(void);
ULTRA_ABI ultra_status ultra_runtime_check_abi(uint32_t requested);
ULTRA_ABI ultra_status ultra_runtime_create(const ultra_runtime_options*,
                                            ultra_runtime_handle* out);
ULTRA_ABI ultra_status ultra_runtime_initialize(ultra_runtime_handle);
ULTRA_ABI ultra_status ultra_runtime_post(ultra_runtime_handle, ultra_task_fn, void* userdata,
                                          ultra_cleanup_fn);
ULTRA_ABI ultra_status ultra_runtime_run(ultra_runtime_handle, int32_t* exit_code);
ULTRA_ABI ultra_status ultra_runtime_request_stop(ultra_runtime_handle);
ULTRA_ABI ultra_status ultra_runtime_shutdown(ultra_runtime_handle);
ULTRA_ABI ultra_status ultra_runtime_destroy(ultra_runtime_handle);
ULTRA_ABI ultra_status ultra_permission_check(ultra_runtime_handle, uint32_t permission);
ULTRA_ABI ultra_status ultra_permission_grant(ultra_runtime_handle, uint32_t permission);
ULTRA_ABI ultra_status ultra_permission_revoke(ultra_runtime_handle, uint32_t permission);
ULTRA_ABI ultra_status ultra_resource_register(ultra_runtime_handle, const uint8_t* data,
                                               uint64_t size, ultra_resource_handle* out);
ULTRA_ABI ultra_status ultra_resource_load_file(ultra_runtime_handle, const char* path,
                                                uint64_t size, ultra_resource_handle* out);
ULTRA_ABI ultra_status ultra_resource_read(ultra_runtime_handle, ultra_resource_handle,
                                           uint64_t offset, uint8_t* destination, uint64_t capacity,
                                           uint64_t* written);
ULTRA_ABI ultra_status ultra_resource_release(ultra_runtime_handle, ultra_resource_handle);
#ifdef __cplusplus
}
#endif
#endif
