#ifndef RDNA4_TEST_KERNEL_EXPORT_H
#define RDNA4_TEST_KERNEL_EXPORT_H
#include <SupportDefs.h>
#include <stdlib.h>
[[noreturn]] inline void panic(const char*) { abort(); }
#endif
