#include <Library/PcdLib.h>
#include <Library/ArmLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/HobLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PlatformPrePiLib.h>

#include "PlatformUtils.h"

VOID PlatformInitialize()
{
  // Disable MTK Watchdog Timer to prevent reboot during UEFI initialization.
  // WDT base: 0x10007000 (from DTB watchdog@10007000)
  // WDT_MODE register at offset 0x00: bit0=enable, key field=bits[31:24]
  // Writing 0x22000000 = key(0x22)<<24 | enable=0 → disables WDT
  MmioWrite32(0x10007000, 0x22000000);
}
