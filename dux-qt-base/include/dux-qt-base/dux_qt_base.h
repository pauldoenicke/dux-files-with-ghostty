#pragma once

#if !defined(_WIN32)
#define DQB_EXPORT
#elif defined(DQB_BUILD)
#define DQB_EXPORT __declspec(dllexport)
#else
#define DQB_EXPORT __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Runs the quickshell command line (same argv contract as the qs binary,
 * argv[0] included) and returns its exit code. Call once per process from
 * the main thread. */
DQB_EXPORT int dqb_main(int argc, char** argv);

DQB_EXPORT const char* dqb_version(void);
DQB_EXPORT const char* dqb_git_revision(void);

#ifdef __cplusplus
}
#endif
