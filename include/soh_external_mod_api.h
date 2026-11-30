#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOH_EXTERNAL_MOD_API_VERSION 1u

struct SohExternalNotificationRequest {
    const char* message;
    float duration_seconds;
    uint8_t mute;
};

typedef int (*SohExternalIsReadyFn)(void);
typedef int (*SohExternalEmitNotificationFn)(const struct SohExternalNotificationRequest* request);

struct SohExternalModApi {
    uint32_t api_version;
    uint32_t struct_size;
    const char* build_id;
    SohExternalIsReadyFn is_ready;
    SohExternalEmitNotificationFn emit_notification;
};

typedef int (*SohExternalModApiGetFn)(uint32_t requested_version, uint32_t requested_size,
                                       struct SohExternalModApi* out_api);

#ifdef __cplusplus
}
#endif
