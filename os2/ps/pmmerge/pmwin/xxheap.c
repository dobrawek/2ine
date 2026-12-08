/* Public domain. No rights reserved. Wholly AI-authored. */
/* WinXX*: the private PM heaps PMCTLS allocates its control data from (PMMERGE
   ordinals 5424-5429 and 5475). Blocks live in guest mappings and are named by guest
   addresses, so both execution backends hand the guest memory it can address. A heap
   handle is opaque to its callers. */
#include "os2/include/private/pmwinp.h"
#include "os2/include/private/pmp.h"
#include "formats/endian.h"
#include "host/sync.h"
#include <stdlib.h>
#include <string.h>

enum
{
    XX_HEAP_LIMIT = 256,
    /* Handles are small tagged indices, never guest addresses. */
    XX_HANDLE_TAG = 0x58480000u, /* "XH" */
    XX_HANDLE_INDEX = 0xffffu,
    /* Block header: payload bytes, then XX_BLOCK_USED or 0. */
    XX_BLOCK_SIZE = 0,
    XX_BLOCK_STATE = 4,
    XX_BLOCK_HEADER_BYTES = 8,
    XX_BLOCK_USED = 0x55534544u, /* "USED" */
    XX_ALIGNMENT = 8,
    XX_ARENA_BYTES = 256 * 1024,
    XX_ALLOCATION_LIMIT = 64 * 1024 * 1024
};

typedef struct XxArena
{
    LxGuestMapping *mapping;
    uint8_t *host;
    uint32_t guest, size;
    struct XxArena *next;
} XxArena;

typedef struct XxHeap
{
    XxArena *arenas;
    int open;
} XxHeap;

static XxHeap Heaps[XX_HEAP_LIMIT];
static LxHostMutex *HeapLock;
static LxHostOnce HeapOnce = LX_HOST_ONCE_INIT;

static void xxCreateLock(void)
{
    HeapLock = lx_host_mutex_create(0, 0);
}

static int xxLock(void)
{
    lx_host_once(&HeapOnce, xxCreateLock);
    return HeapLock && lx_host_mutex_lock(HeapLock, UINT32_MAX) == LX_HOST_LOCK_OK;
}

static void xxUnlock(void)
{
    lx_host_mutex_unlock(HeapLock);
}

static void xxStore(uint8_t *at, uint32_t value)
{
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
    at[2] = (uint8_t)(value >> 16);
    at[3] = (uint8_t)(value >> 24);
}

static XxHeap *xxHeap(ULONG handle)
{
    const uint32_t index = handle & XX_HANDLE_INDEX;
    if ((handle & ~(uint32_t)XX_HANDLE_INDEX) != XX_HANDLE_TAG || !index || index > XX_HEAP_LIMIT)
        return NULL;
    return Heaps[index - 1].open ? &Heaps[index - 1] : NULL;
}

static XxArena *xxAddArena(XxHeap *heap, uint32_t payload)
{
    size_t size = XX_ARENA_BYTES;
    while (size < (size_t)payload + XX_BLOCK_HEADER_BYTES)
        size *= 2;
    XxArena *arena = calloc(1, sizeof *arena);
    if (!arena)
        return NULL;
    arena->mapping =
        lx_execution_map(GProcessState.execution, 0, size, LX_GUEST_READ | LX_GUEST_WRITE, 0);
    if (!arena->mapping)
    {
        free(arena);
        return NULL;
    }
    arena->host = lx_execution_mapping_host(arena->mapping);
    arena->guest = lx_execution_mapping_address(arena->mapping);
    arena->size = (uint32_t)size;
    /* One free block spans the new arena. */
    xxStore(arena->host + XX_BLOCK_SIZE, arena->size - XX_BLOCK_HEADER_BYTES);
    xxStore(arena->host + XX_BLOCK_STATE, 0);
    arena->next = heap->arenas;
    heap->arenas = arena;
    return arena;
}

/* First fit; adjacent free blocks merge as the scan passes them. */
static uint32_t xxAllocateIn(XxArena *arena, uint32_t payload)
{
    uint32_t at = 0;
    while (at + XX_BLOCK_HEADER_BYTES <= arena->size)
    {
        uint8_t *block = arena->host + at;
        uint32_t size = tb_le32(block + XX_BLOCK_SIZE);
        if (size > arena->size - at - XX_BLOCK_HEADER_BYTES)
            return 0; /* A guest overwrote the header; leave the arena alone. */
        if (tb_le32(block + XX_BLOCK_STATE) != XX_BLOCK_USED)
        {
            uint32_t next = at + XX_BLOCK_HEADER_BYTES + size;
            while (next + XX_BLOCK_HEADER_BYTES <= arena->size &&
                   tb_le32(arena->host + next + XX_BLOCK_STATE) != XX_BLOCK_USED)
            {
                const uint32_t following = tb_le32(arena->host + next + XX_BLOCK_SIZE);
                if (following > arena->size - next - XX_BLOCK_HEADER_BYTES)
                    return 0;
                size += XX_BLOCK_HEADER_BYTES + following;
                next += XX_BLOCK_HEADER_BYTES + following;
            }
            xxStore(block + XX_BLOCK_SIZE, size);
            if (size >= payload)
            {
                if (size - payload >= XX_BLOCK_HEADER_BYTES + XX_ALIGNMENT)
                {
                    uint8_t *rest = block + XX_BLOCK_HEADER_BYTES + payload;
                    xxStore(rest + XX_BLOCK_SIZE, size - payload - XX_BLOCK_HEADER_BYTES);
                    xxStore(rest + XX_BLOCK_STATE, 0);
                    xxStore(block + XX_BLOCK_SIZE, payload);
                }
                xxStore(block + XX_BLOCK_STATE, XX_BLOCK_USED);
                return arena->guest + at + XX_BLOCK_HEADER_BYTES;
            }
        }
        at += XX_BLOCK_HEADER_BYTES + size;
    }
    return 0;
}

/* The used block holding a guest address, with its arena. */
static uint8_t *xxBlock(XxHeap *heap, ULONG address)
{
    for (XxArena *arena = heap->arenas; arena; arena = arena->next)
    {
        if (address < arena->guest + XX_BLOCK_HEADER_BYTES || address >= arena->guest + arena->size)
            continue;
        uint8_t *block = arena->host + (address - arena->guest) - XX_BLOCK_HEADER_BYTES;
        return tb_le32(block + XX_BLOCK_STATE) == XX_BLOCK_USED ? block : NULL;
    }
    return NULL;
}

static ULONG xxAllocate(XxHeap *heap, ULONG size)
{
    if (!size || size > XX_ALLOCATION_LIMIT)
        return 0;
    const uint32_t payload = (size + XX_ALIGNMENT - 1) & ~(uint32_t)(XX_ALIGNMENT - 1);
    uint32_t address = 0;
    for (XxArena *arena = heap->arenas; arena && !address; arena = arena->next)
        address = xxAllocateIn(arena, payload);
    if (!address)
    {
        XxArena *arena = xxAddArena(heap, payload);
        address = arena ? xxAllocateIn(arena, payload) : 0;
    }
    return address;
}

ULONG WinXXCreateHeap2(ULONG selector, ULONG size, ULONG flags, ULONG parameter_bytes,
                       ULONG parameters)
{
    TRACE_NATIVE("WinXXCreateHeap2(%u, %u, %u, %u, %#x)", (uint)selector, (uint)size, (uint)flags,
                 (uint)parameter_bytes, (uint)parameters);
    ULONG handle = 0;
    if (!xxLock())
        return 0;
    for (unsigned i = 0; i < XX_HEAP_LIMIT && !handle; i++)
    {
        if (Heaps[i].open)
            continue;
        Heaps[i].open = 1;
        Heaps[i].arenas = NULL;
        handle = XX_HANDLE_TAG | (i + 1);
    }
    xxUnlock();
    return handle;
}

ULONG WinXXCreateHeap(ULONG selector, ULONG size, ULONG flags)
{
    return WinXXCreateHeap2(selector, size, flags, 0, 0);
}

ULONG WinXXDestroyHeap(ULONG handle)
{
    TRACE_NATIVE("WinXXDestroyHeap(%#x)", (uint)handle);
    if (!xxLock())
        return handle;
    XxHeap *heap = xxHeap(handle);
    if (heap)
    {
        while (heap->arenas)
        {
            XxArena *arena = heap->arenas;
            heap->arenas = arena->next;
            lx_execution_unmap(GProcessState.execution, arena->mapping);
            free(arena);
        }
        heap->open = 0;
    }
    xxUnlock();
    /* Like WinDestroyHeap: zero reports success. */
    return heap ? 0 : handle;
}

ULONG WinXXAllocMem(ULONG handle, ULONG size)
{
    if (!xxLock())
        return 0;
    XxHeap *heap = xxHeap(handle);
    const ULONG address = heap ? xxAllocate(heap, size) : 0;
    xxUnlock();
    TRACE_NATIVE("WinXXAllocMem(%#x, %u) -> %#x", (uint)handle, (uint)size, (uint)address);
    return address;
}

ULONG WinXXFreeMem(ULONG handle, ULONG address)
{
    TRACE_NATIVE("WinXXFreeMem(%#x, %#x)", (uint)handle, (uint)address);
    if (!xxLock())
        return address;
    XxHeap *heap = xxHeap(handle);
    uint8_t *block = heap ? xxBlock(heap, address) : NULL;
    if (block)
        xxStore(block + XX_BLOCK_STATE, 0);
    xxUnlock();
    return block ? 0 : address;
}

ULONG WinXXReallocMem(ULONG handle, ULONG address, ULONG size)
{
    TRACE_NATIVE("WinXXReallocMem(%#x, %#x, %u)", (uint)handle, (uint)address, (uint)size);
    if (!xxLock())
        return 0;
    ULONG result = 0;
    XxHeap *heap = xxHeap(handle);
    uint8_t *block = heap && address ? xxBlock(heap, address) : NULL;
    if (heap && !address)
        result = xxAllocate(heap, size);
    else if (block)
    {
        const uint32_t held = tb_le32(block + XX_BLOCK_SIZE);
        if (size && size <= held)
            result = address;
        else if ((result = xxAllocate(heap, size)) != 0)
        {
            uint8_t *target = xxBlock(heap, result);
            memcpy(target + XX_BLOCK_HEADER_BYTES, block + XX_BLOCK_HEADER_BYTES, held);
            xxStore(block + XX_BLOCK_STATE, 0);
        }
    }
    xxUnlock();
    return result;
}
