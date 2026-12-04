#ifndef VIBRANCE_UI_CORE_OFFERING_H
#define VIBRANCE_UI_CORE_OFFERING_H

#ifdef __cplusplus
#define VIBRANCE_OFFERING_EXTERN_C extern "C"
extern "C" {
#else
#define VIBRANCE_OFFERING_EXTERN_C
#endif

typedef int (*VibranceOfferingMainV1)(int argc, char** argv);

#ifdef __cplusplus
}
#endif

#define VIBRANCE_OFFERING_ENTRY_NAME "vibrance_offering_main_v1"

#if defined(VIBRANCE_OFFERING_STANDALONE)
#define VIBRANCE_DEFINE_OFFERING(run) \
    int main(int argc, char** argv) { return (run)(argc, argv); }
#else
#if defined(_WIN32)
#define VIBRANCE_OFFERING_EXPORT __declspec(dllexport)
#else
#define VIBRANCE_OFFERING_EXPORT __attribute__((visibility("default")))
#endif
#define VIBRANCE_DEFINE_OFFERING(run) \
    VIBRANCE_OFFERING_EXTERN_C VIBRANCE_OFFERING_EXPORT \
    int vibrance_offering_main_v1(int argc, char** argv) { return (run)(argc, argv); }
#endif

#endif
