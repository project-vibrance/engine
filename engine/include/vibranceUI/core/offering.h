#ifndef VIBRANCE_UI_CORE_OFFERING_H
#define VIBRANCE_UI_CORE_OFFERING_H

#include <stdint.h>

#ifdef __cplusplus
#define VIBRANCE_OFFERING_EXTERN_C extern "C"
extern "C" {
#else
#define VIBRANCE_OFFERING_EXTERN_C
#endif

typedef int (*VibranceOfferingMainV1)(int argc, char** argv);

enum VibranceOfferingViewPlatformV1
{
    VIBRANCE_OFFERING_VIEW_WIN32 = 1,
    VIBRANCE_OFFERING_VIEW_APPKIT = 2,
    VIBRANCE_OFFERING_VIEW_GTK3 = 3
};

typedef struct VibranceOfferingViewHostV1
{
    uint32_t size;
    uint32_t platform;
    void* parent;
} VibranceOfferingViewHostV1;

typedef struct VibranceOfferingViewV1
{
    uint32_t size;
    void* context;
    void (*resize)(void* context, int width, int height);
    void (*destroy)(void* context);
} VibranceOfferingViewV1;

typedef int (*VibranceOfferingMountV1)(const VibranceOfferingViewHostV1* host, VibranceOfferingViewV1* view);

#ifdef __cplusplus
}
#endif

#define VIBRANCE_OFFERING_ENTRY_NAME "vibrance_offering_main_v1"
#define VIBRANCE_OFFERING_MOUNT_NAME "vibrance_offering_mount_v1"

#if defined(VIBRANCE_OFFERING_STANDALONE)
#define VIBRANCE_DEFINE_OFFERING(run) \
    int main(int argc, char** argv) { return (run)(argc, argv); }
#define VIBRANCE_DEFINE_OFFERING_VIEW(mount)
#else
#if defined(_WIN32)
#define VIBRANCE_OFFERING_EXPORT __declspec(dllexport)
#else
#define VIBRANCE_OFFERING_EXPORT __attribute__((visibility("default")))
#endif
#define VIBRANCE_DEFINE_OFFERING(run) \
    VIBRANCE_OFFERING_EXTERN_C VIBRANCE_OFFERING_EXPORT \
    int vibrance_offering_main_v1(int argc, char** argv) { return (run)(argc, argv); }
#define VIBRANCE_DEFINE_OFFERING_VIEW(mount) \
    VIBRANCE_OFFERING_EXTERN_C VIBRANCE_OFFERING_EXPORT \
    int vibrance_offering_mount_v1(const VibranceOfferingViewHostV1* host, VibranceOfferingViewV1* view) \
        { return (mount)(host, view); }
#endif

#endif
