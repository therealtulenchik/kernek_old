#ifndef KERNEK_PAGE_SIZE_H
#define KERNEK_PAGE_SIZE_H

// Fallback page size 1KB
#define FALLBACK_PAGE_SIZE 1024

// Define architecture
#if defined(__x86_64__)
#define PAGE_SIZE 16384

#elif defined(__aarch64__)
#define PAGE_SIZE 16384

#elif defined(__arm__)
#define PAGE_SIZE 1024

#else
#define PAGE_SIZE FALLBACK_PAGE_SIZE

#endif

#endif
