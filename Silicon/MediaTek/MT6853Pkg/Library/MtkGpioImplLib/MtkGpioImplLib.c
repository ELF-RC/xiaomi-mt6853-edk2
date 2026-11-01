/*
 * MT6853 GPIO Configuration
 *
 * GPIO base: 0x10005000 (DTB line 955: gpio@10005000, reg=<0x0 0x10005000 0x0 0x1000>)
 * IOCFG bases (DTB lines 894-940):
 *   RT=0x11ea0000 (iocfg_rt@11ea0000)
 *   RB=0x11c30000 (iocfg_rb@11c30000)
 *   RM=0x11c20000 (iocfg_rm@11c20000)
 *   BM=0x11d10000 (iocfg_bm@11d10000)
 *   BL=0x11d30000 (iocfg_bl@11d30000)
 *   BR=0x11d40000 (iocfg_br@11d40000)
 *   LM=0x11e20000 (iocfg_lm@11e20000)
 *   TL=0x11f30000 (iocfg_tl@11f30000)
 * Max GPIO: 203 (0xcb from DTB line 978: gpio-ranges = <0x2 0x0 0x0 0xcb>)
 */

#include <Protocol/MtkGpio.h>

MTK_GPIO_PLATFORM_INFO PlatformInfo = {
  .BaseAddr      = 0x10005000,
  .SetOffset     = 0x4,
  .ResetOffset   = 0x8,
  .DirOffset     = 0x0,
  .DataOutOffset = 0x100,
  .DataInOffset  = 0x200,
  .ModeOffset    = 0x300,
  .MaxPin        = 203
};

struct MTK_GPIO_DRV_TABLE DrvTable[] = {};
struct MTK_GPIO_R_TABLE RTable[] = {};
struct MTK_GPIO_PUPD_TABLE PupdTable[] = {};