#ifndef VIBRANCE_UI_CORE_APP_MODULE_H
#define VIBRANCE_UI_CORE_APP_MODULE_H

#include <stdint.h>

#ifdef __cplusplus
#define VIBRANCE_APPMODULE_EXTERN_C extern "C"
extern "C" {
#else
#define VIBRANCE_APPMODULE_EXTERN_C
#endif

typedef int (*VibranceAppModuleMainV1)(int argc, char** argv);

enum VibranceAppModuleViewPlatformV1
{
    VIBRANCE_APPMODULE_VIEW_WIN32 = 1,
    VIBRANCE_APPMODULE_VIEW_APPKIT = 2,
    VIBRANCE_APPMODULE_VIEW_GTK3 = 3
};

typedef struct VibranceAppModuleViewHostV1
{
    uint32_t size;
    uint32_t platform;
    void* parent;
} VibranceAppModuleViewHostV1;

typedef struct VibranceAppModuleViewV1
{
    uint32_t size;
    void* context;
    void (*resize)(void* context, int width, int height);
    void (*destroy)(void* context);
} VibranceAppModuleViewV1;

typedef int (*VibranceAppModuleMountV1)(const VibranceAppModuleViewHostV1* host, VibranceAppModuleViewV1* view);

#ifdef __cplusplus
}
#endif

#define VIBRANCE_APPMODULE_ENTRY_NAME "vibrance_appmodule_main_v1"
#define VIBRANCE_APPMODULE_MOUNT_NAME "vibrance_appmodule_mount_v1"

#if defined(VIBRANCE_APPMODULE_STANDALONE)
#define VIBRANCE_DEFINE_APPMODULE(run) \
    int main(int argc, char** argv) { return (run)(argc, argv); }
#define VIBRANCE_DEFINE_APPMODULE_VIEW(mount)
#else
#if defined(_WIN32)
#define VIBRANCE_APPMODULE_EXPORT __declspec(dllexport)
#else
#define VIBRANCE_APPMODULE_EXPORT __attribute__((visibility("default")))
#endif
#define VIBRANCE_DEFINE_APPMODULE(run) \
    VIBRANCE_APPMODULE_EXTERN_C VIBRANCE_APPMODULE_EXPORT \
    int vibrance_appmodule_main_v1(int argc, char** argv) { return (run)(argc, argv); }
#define VIBRANCE_DEFINE_APPMODULE_VIEW(mount) \
    VIBRANCE_APPMODULE_EXTERN_C VIBRANCE_APPMODULE_EXPORT \
    int vibrance_appmodule_mount_v1(const VibranceAppModuleViewHostV1* host, VibranceAppModuleViewV1* view) \
        { return (mount)(host, view); }
#endif

#endif
