/* Public domain. No rights reserved. Wholly AI-authored. */
/* WinMsp*: the suballocation pool PMCTLS keeps in a shared memory object for its
   control instance data (PMMERGE ordinals 5418 and 5420). The pool header and every
   block header are guest words inside the pool, so each process mapping the shared
   object sees the same state. Blocks are handed out in address order and are not
   reused: PMCTLS imports no release entry. */
#include "os2/include/private/pmwinp.h"
#include "os2/include/private/pmp.h"
#include "os2/include/bseerr.h"
#include "formats/endian.h"
#include <string.h>

enum
{
    /* Pool header words. */
    MSP_SIGNATURE = 0,
    MSP_SIZE = 4,
    MSP_NEXT = 8,
    MSP_FLAGS = 12,
    MSP_HEADER_BYTES = LX_PM_MSP_HEADER_BYTES,
    /* Each block is preceded by its length and aligned for a guest pointer pair. */
    MSP_BLOCK_HEADER_BYTES = 8,
    MSP_ALIGNMENT = 8,
    MSP_SIGNATURE_VALUE = 0x50534d32 /* "2MSP" */
};

static uint32_t mspLoad(const uint8_t *pool, unsigned field)
{
    return tb_le32(pool + field);
}

static void mspStore(uint8_t *pool, unsigned field, uint32_t value)
{
    pool[field] = (uint8_t)value;
    pool[field + 1] = (uint8_t)(value >> 8);
    pool[field + 2] = (uint8_t)(value >> 16);
    pool[field + 3] = (uint8_t)(value >> 24);
}

ULONG lx_pm_msp_size(const void *header)
{
    return mspLoad(header, MSP_SIGNATURE) == MSP_SIGNATURE_VALUE ? mspLoad(header, MSP_SIZE) : 0;
}

APIRET WinMspInit(PVOID memory, ULONG size, ULONG flags)
{
    TRACE_NATIVE("WinMspInit(%p, %u, %u)", memory, (uint)size, (uint)flags);
    uint8_t *pool = memory;
    if (!pool || size < MSP_HEADER_BYTES + MSP_BLOCK_HEADER_BYTES)
        return ERROR_INVALID_PARAMETER;
    /* A second process attaching to the shared object keeps the existing blocks. */
    if (mspLoad(pool, MSP_SIGNATURE) == MSP_SIGNATURE_VALUE && mspLoad(pool, MSP_SIZE) == size)
        return NO_ERROR;
    mspStore(pool, MSP_SIZE, size);
    mspStore(pool, MSP_NEXT, MSP_HEADER_BYTES);
    mspStore(pool, MSP_FLAGS, flags);
    mspStore(pool, MSP_SIGNATURE, MSP_SIGNATURE_VALUE);
    return NO_ERROR;
}

APIRET WinMspAlloc(PVOID memory, ULONG size, ULONG *offset)
{
    TRACE_NATIVE("WinMspAlloc(%p, %u, %p)", memory, (uint)size, (void *)offset);
    uint8_t *pool = memory;
    *offset = 0;
    if (!pool || mspLoad(pool, MSP_SIGNATURE) != MSP_SIGNATURE_VALUE)
        return ERROR_INVALID_PARAMETER;
    const uint32_t limit = mspLoad(pool, MSP_SIZE);
    if (size > limit)
        return ERROR_DOSSUB_NOMEM;
    const uint32_t bytes =
        MSP_BLOCK_HEADER_BYTES + ((size + MSP_ALIGNMENT - 1) & ~(uint32_t)(MSP_ALIGNMENT - 1));
    /* The next-free word is claimed atomically: processes share the pool. */
    uint32_t *next = (uint32_t *)(void *)(pool + MSP_NEXT);
    uint32_t start = __atomic_load_n(next, __ATOMIC_ACQUIRE);
    do
    {
        if (start > limit || bytes > limit - start)
            return ERROR_DOSSUB_NOMEM;
    } while (!__atomic_compare_exchange_n(next, &start, start + bytes, 0, __ATOMIC_ACQ_REL,
                                          __ATOMIC_ACQUIRE));
    mspStore(pool + start, 0, size);
    memset(pool + start + MSP_BLOCK_HEADER_BYTES, 0, bytes - MSP_BLOCK_HEADER_BYTES);
    *offset = start + MSP_BLOCK_HEADER_BYTES;
    return NO_ERROR;
}
