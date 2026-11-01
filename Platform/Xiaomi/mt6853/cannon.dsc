## @file
#  Xiaomi cannon (Redmi Note 9 5G, MediaTek MT6853T) UEFI platform.
#
#  Device-level PCDs and the FDF live here; SoC definitions (timer, GIC,
#  GPIO/PMIC implementations, core count) live in
#  Silicon/MediaTek/MT6853Pkg/MT6853.dsc.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  PLATFORM_NAME                  = cannon
  PLATFORM_GUID                  = 7B3F1A2C-D4E5-4F60-B172-9D8A6F3E1C5B
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Platform/Xiaomi/mt6853/cannon.fdf
  DEVICE_DXE_FV_COMPONENTS       = Platform/Xiaomi/mt6853/cannon.fdf.inc

[LibraryClasses]
  PlatformMemoryMapLib|Platform/Xiaomi/mt6853/Library/PlatformMemoryMapLib/PlatformMemoryMapLib.inf

!include Silicon/MediaTek/MT6853Pkg/MT6853.dsc

[PcdsFixedAtBuild.common]
  # DRAM window used for the initial MMU mapping.  Not the physical RAM size:
  # the Android DTB memory node (0x3E605000 at 0x40000000) is the kernel view
  # after LK/ATF carveouts.  UEFI maps the whole 1GB above the 0x40000000 base
  # so that the framebuffer at 0x7BE80000 is reachable.
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x40000000

  # UEFI-private regions.  These must stay in sync with
  # Library/PlatformMemoryMapLib/PlatformMemoryMapLib.c.
  gArmTokenSpaceGuid.PcdCpuVectorBaseAddress|0x40C40000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackBase|0x40C00000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackSize|0x00040000   # 256KB
  gMediaTekTokenSpaceGuid.PcdUefiMemPoolBase|0x40C50000
  gMediaTekTokenSpaceGuid.PcdUefiMemPoolSize|0x075B0000   # ~117MB

  # Framebuffer: 1080x2340 panel @ 32bpp.
  # 0x7BE80000 is LK's runtime mblock_reserve allocation (OVL0_2L L0_ADDR at
  # 0x14006f40 on a live unit), not an Android DTB value.  The hardware row
  # stride is 1088 px, so Width is set to the stride; VisibleWidth carries the
  # real panel width.
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferAddress|0x7BE80000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferWidth|1088
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferHeight|2340
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferVisibleWidth|1080
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferVisibleHeight|2340
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferLayers|2

[PcdsFixedAtBuild.common]
  # Keep DEBUG output readable on-panel: ERROR|WARN|LOAD, no INFO flood.
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x80000006
  gEfiMdePkgTokenSpaceGuid.PcdPlatformBootTimeOut|3

[Components.common]
  # Timer verification driver. It is only placed into the FV when
  # ENABLE_TIMER_TEST=1 is passed by build.sh (TIMER_TEST in cannon.conf).
  MT6853Pkg/Drivers/CannonTimerTestDxe/CannonTimerTestDxe.inf
