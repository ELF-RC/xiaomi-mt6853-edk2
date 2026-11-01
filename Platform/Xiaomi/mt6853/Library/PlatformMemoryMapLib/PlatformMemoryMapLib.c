#include <Library/BaseLib.h>
#include <Library/PlatformMemoryMapLib.h>

static ARM_MEMORY_REGION_DESCRIPTOR_EX gDeviceMemoryDescriptorEx[] = {
/*                                                    EFI_RESOURCE_ EFI_RESOURCE_ATTRIBUTE_ EFI_MEMORY_TYPE ARM_REGION_ATTRIBUTE_
     MemLabel(32 Char.),  MemBase,    MemSize, BuildHob, ResourceType, ResourceAttribute, MemoryType, CacheAttributes
--------------------- Register ---------------------*/

    /* Peripherals: 0x00000000 - 0x1B000000 */
    {"Periphs",           0x00000000, 0x1B000000, AddMem, MEM_RES, UNCACHEABLE,  RtCode,   NS_DEVICE},

    //--------------------- DDR (DRAM base = 0x40000000) ---------------------
    // UEFI memory layout follows edk2-mtk convention (see emeraldPkg).
    // Android DTB memory node (0x3E605000) is kernel-visible RAM after LK/ATF
    // carveouts — NOT the total RAM. UEFI places its own structures independently.

    /* 0x40000000 - 0x400C0000: Free DRAM before UEFI stack (12MB) */
    {"DDR Memory 1",      0x040000000, 0x000C00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN},

    /* 0x400C00000: UEFI Stack (256KB) */
    {"UEFI Stack",        0x040C00000, 0x000040000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},

    /* 0x400C40000: CPU Vectors (64KB) */
    {"CPU Vectors",       0x040C40000, 0x000010000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK},

    /* 0x400C50000: DXE Heap / UEFI Pool (~117MB) */
    {"DXE Heap",          0x040C50000, 0x075B0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},

    /* 0x48200000: BL31 / ATF (2MB reserved)
       ATF is loaded by Preloader at runtime via SMC, address is dynamic.
       This region is a conservative reservation (same as emeraldPkg). */
    {"BL31",              0x048200000, 0x000200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},

    /* 0x48400000 - 0x4FC00000: Free DRAM (124MB) */
    {"DDR Memory 2",      0x048400000, 0x007C00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},

    /* 0x50000000: UEFI FD (7MB) — matches PlatformBuild.py FD_BASE=0x50000000 */
    {"UEFI FD",           0x050000000, 0x000700000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK},

    /* Free DRAM after UEFI FD up to the real framebuffer at 0x7BE80000.
       Size 0x2B780000 => 0x50700000 + 0x2B780000 = 0x7BE80000 (fb start). */
    {"DDR Memory 3",      0x050700000, 0x02B780000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},

    /* ATF/TEE: MicroTrust TEEI — address is runtime-dynamic via SMC.
       DTB reserved-memory nodes use alloc-ranges (not fixed addresses),
       so they are dynamically allocated by the kernel, not by UEFI.
       For UEFI we only avoid LK (0x4C400000, already covered above) and
       place our FD before the framebuffer region. */

    /* Framebuffer: 0x7BE80000 (OVL0_2L L0_ADDR, read back live from the display
       controller -- probe confirmed THIS is the scanned fb, pitch=1088).
       Size: 1088×2340×4bpp ≈ 9.8MB; reserve 24MB (0x1800000) to be safe. */
    {"Framebuffer",       0x07BE80000, 0x001800000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN},

    /* Remaining DRAM after framebuffer: 0x7D680000 .. 0x80000000 */
    {"DDR Memory 4",      0x07D680000, 0x002980000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},

//------------------- Terminator for MMU ---------------------
{"Terminator", 0, 0, 0, 0, 0, 0, 0}};

ARM_MEMORY_REGION_DESCRIPTOR_EX *GetPlatformMemoryMap()
{
  return gDeviceMemoryDescriptorEx;
}