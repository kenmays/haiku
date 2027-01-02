#ifndef RDNA4_TEST_SUPPORT_DEFS_H
#define RDNA4_TEST_SUPPORT_DEFS_H
#include <stdint.h>
#include <stddef.h>
typedef int32_t status_t;
typedef int32_t area_id;
typedef int32_t sem_id;
typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
#define B_OK 0
#define B_ERROR (-1)
#define B_BAD_VALUE (-2)
#define B_BUSY (-3)
#define B_NOT_ALLOWED (-4)
#define B_PAGE_SIZE 4096
#endif
