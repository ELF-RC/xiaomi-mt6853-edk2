//
// MT6853 PWRAP Configuration
//
// MT6853 uses the PMIF / ARB_V3 interface (kernel drivers/soc/mediatek/
// mtk-pmic-wrap.c: pwrap_mt6853 = { .caps = PWRAP_CAP_ARB_V3,
// .init_done = PWRAP_STATE_INIT_DONE0_V3 }), NOT the legacy mt6785 PWRAP the
// previous version of this file wrongly copied. The offsets below are taken
// straight from the kernel mt6853_regs[] table:
//
//     PMIF_INIT_DONE          = 0x000   (enum slot [0])
//     PMIF_SWINF_2_ACC        = 0xC80   (enum slot [1], = WACS2_CMD)
//     PMIF_SWINF_2_VLD_CLR    = 0xCA4   (enum slot [2], = WACS2_VLDCLR)
//     PMIF_SWINF_2_STA        = 0xCA8   (enum slot [3], = WACS2_RDATA/FSM)
//     PMIF_SWINF_2_WDATA_31_0 = 0xC84   (enum slot [4])
//     PMIF_SWINF_2_RDATA_31_0 = 0xC94   (enum slot [5])
//
// This is byte-for-byte the same layout as the WORKING MT6789 (emerald) config
// shifted by +0x400 on the SWINF block, confirming MT6853 and MT6789 share the
// same PMIF IP generation. ArbCap MUST be TRUE so PmicWrapperDxe takes the
// SWINF_2_ACC / SWINF_2_RDATA_31_0 access path (bit29 write flag, FSM read
// from STA via (v>>1)&0x7) instead of the legacy WACS2_CMD packing.
//
// RegMap[] order matches the MTK_PWRAP_REG enum:
//   {INIT_DONE2, WACS2_CMD, WACS2_VLDCLR, WACS2_RDATA,
//    SWINF_2_WDATA_31_0, SWINF_2_RDATA_31_0}
// The previous file only filled 4 entries, leaving WDATA/RDATA (=0), which
// would alias offset 0 and break every PMIC access.

#include <Protocol/MtkPmicWrapper.h>

MTK_PWRAP_REG PwrapRegs[] = {
  0x0,    // INIT_DONE2        (PMIF_INIT_DONE)
  0xC80,  // WACS2_CMD         (SWINF_2_ACC)
  0xCA4,  // WACS2_VLDCLR      (SWINF_2_VLD_CLR)
  0xCA8,  // WACS2_RDATA       (SWINF_2_STA, used by WacsGetFsm)
  0xC84,  // SWINF_2_WDATA_31_0
  0xC94,  // SWINF_2_RDATA_31_0
};

MTK_PWRAP_PLATFORM_INFO PlatformInfo = {
  0x10026000, // Base (pwrap@10026000 from MT6853 DTB)
  PwrapRegs,
  TRUE        // Have ARB Capability (PMIF / ARB_V3)
};