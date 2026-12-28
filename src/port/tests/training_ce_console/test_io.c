/* The importer's test: files and memory, with the PC's own headers. */
#include <stdio.h>
#include <string.h>
#include <windows.h>

int test_game(void);
static const char* folder;
static void* blocks[4096];
static int block_count;

/* A block that ends at a page nothing may touch (8-byte aligned, so up to 7 bytes are slack). */
static void* guarded(unsigned size)
{
    DWORD old;
    unsigned pages = (size + 15 + 4095) / 4096 + 1;
    char* p = VirtualAlloc(NULL, pages * 4096ULL, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    VirtualProtect(p + (pages - 1) * 4096, 4096, PAGE_NOACCESS, &old);
    if (p == NULL || block_count == 4096) { printf("out of test blocks\n"); __builtin_trap(); }
    blocks[block_count++] = p;
    return p + (pages - 1) * 4096 - ((size + 7) & ~7u);
}
void* test_guarded(const void* data, unsigned size) { void* p = guarded(size); memcpy(p, data, size); return p; }
void test_free_all(void) { while (block_count) VirtualFree(blocks[--block_count], 0, MEM_RELEASE); }
void* test_read(const char* name, unsigned* size)
{
    static char buf[4][0x200000]; static int n; char path[512];
    FILE* f; sprintf(path, "%s/%s", folder, name);
    f = fopen(path, "rb"); *size = fread(buf[n], 1, sizeof(buf[0]), f); fclose(f);
    return buf[n++];
}

void* mex_calloc(int size) { void* p = guarded(size); memset(p, 0, size); return p; }
void HSD_Free(void* p) {}
void* mex_memcpy(void* d, const void* s, size_t n) { return memcpy(d, s, n); }
void* mex_memset(void* d, int c, size_t n) { return memset(d, c, n); }
int mex_memcmp(const void* a, const void* b, size_t n) { return memcmp(a, b, n); }
void OSReport(const char* m, ...) {}
void mu_addr32_failed(void) { printf("an address over 4 GB in a 4-byte place\n"); __builtin_trap(); }

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    folder = argv[1];
    if (VirtualAlloc((void*) 0x80000000ULL, 0x1800000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) == NULL) {
        printf("no memory at 0x80000000\n");
        return 2;
    }
    return test_game();
}
