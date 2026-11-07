## @file
#
#  Copyright (c) 2011-2015, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2016, Intel Corporation. All rights reserved.
#  Copyright (c) 2018 - 2019, Bingxing Wang. All rights reserved.
#  Copyright (c) 2022, Xilin Wu. All rights reserved.
#  Copyright (c) 2024, cannon UEFI authors. All rights reserved.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################

[Defines]
  SOC_PLATFORM            = mt6853
# MT6853: use the Non-secure physical timer (CNTP, PPI 30).
# The virtual timer (CNTV, PPI 27) is routed to Group 0 Secure by the MTK ATF
# image; Non-secure software cannot move it back to Group 1 while
# GICD_CTLR.DS == 0 (IGROUPR0 bit writes are RAZ/WI), so the UEFI timer
# tick never fires (ISPENDR0 bit27=1, ISENABLER0 bit27=1, IAR1 = 1023).
# PPI 30 is architecturally Group 1 Non-secure and is what Linux uses here.
  USE_PHYSICAL_TIMER      = TRUE
  HAS_BROKEN_TIMER        = FALSE

!include MediaTekPkg/MediaTekCommonDsc.inc

[PcdsFixedAtBuild.common]
  # MT6853: Timer clock-frequency = 0xc65d40 = 13000000 (13MHz), from DTB line 769
  gArmTokenSpaceGuid.PcdArmArchTimerFreqInHz|13000000
  # ARMv8 arch timer interrupts from DTB line 768: interrupts = <1 0xd 4 1 0xe 4 1 0xb 4 1 0xa 4>
  # Secure=13(0xd), Non-secure=14(0xe), Virt=11(0xb), Hyp=10(0xa) → +16 for SPI base
  gArmTokenSpaceGuid.PcdArmArchTimerSecIntrNum|29
  gArmTokenSpaceGuid.PcdArmArchTimerIntrNum|30
  gArmTokenSpaceGuid.PcdArmArchTimerVirtIntrNum|27
  gArmTokenSpaceGuid.PcdArmArchTimerHypIntrNum|26
  # GICv3 from DTB line 744: interrupt-controller { compatible="arm,gic-v3";
  #   reg = <0x0 0xc000000 0x0 0x40000  0x0 0xc040000 0x0 0x200000  0x0 0xc53d668 0x0 0x100>
  #   GICD=0x0C000000, GICR=0x0C040000
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x0c000000
  gArmTokenSpaceGuid.PcdGicRedistributorsBase|0x0c040000
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemTableId|0x202033353836544D   # "MT6853  "
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemRevision|0x00000850
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultCreatorId|0x204B544D           # "MTK "

  # MT6853T: 2×Cortex-A76 (big) + 6×Cortex-A55 (LITTLE) = 8 cores, 2 clusters
  # From defconfig: CONFIG_NR_CPUS=8, CONFIG_SCHED_MC=y
  gArmPlatformTokenSpaceGuid.PcdCoreCount|8
  gArmPlatformTokenSpaceGuid.PcdClusterCount|2

[LibraryClasses.common]
  KeypadDeviceImplLib|MT6853Pkg/Library/KeypadDeviceImplLib/KeypadDeviceImplLib.inf
  PlatformPeiLib|MT6853Pkg/Library/PlatformPeiLib/PlatformPeiLib.inf
  PlatformPrePiLib|MT6853Pkg/Library/PlatformPrePiLib/PlatformPrePiLib.inf
  MtkGpioImplLib|MT6853Pkg/Library/MtkGpioImplLib/MtkGpioImplLib.inf
  PmicWrapperImplLib|MT6853Pkg/Library/PmicWrapperImplLib/PmicWrapperImplLib.inf
  # MT6359 RTC (main PMIC RTC)
  RealTimeClockLib|MediaTekPkg/Library/MT6358RtcLib/MT6358RtcLib.inf

[Components.common]
  # ACPI tables (FADT/MADT/GTDT/DSDT/DBG2/SPCR/PPTT), packed by the
  # ACPITABLE FDF rule.
  MT6853Pkg/AcpiTables/AcpiTables.inf
  # USB host: platform xHCI -> non-discoverable PciIo -> stock XhciDxe.
  MT6853Pkg/Drivers/MtkXhciDxe/MtkXhciDxe.inf
  MdeModulePkg/Bus/Pci/NonDiscoverablePciDeviceDxe/NonDiscoverablePciDeviceDxe.inf
  MdeModulePkg/Bus/Pci/XhciDxe/XhciDxe.inf

  MediaTekPkg/Drivers/MtkGpioDxe/MtkGpioDxe.inf
  # MT6359P: same DEB bit layout as MT6358, but TOPSTATUS lives at 0x2a
  # (kernel: mt-plat/mt6853/include/mach/upmu_hw.h, MT6359_TOPSTATUS).
  MediaTekPkg/Drivers/MT6358PmicDxe/MT6358PmicDxe.inf {
    <BuildOptions>
      GCC:*_*_*_CC_FLAGS = -DMT6358_TOPSTATUS=0x2a
  }
  EmbeddedPkg/RealTimeClockRuntimeDxe/RealTimeClockRuntimeDxe.inf {
    <LibraryClasses>
      RealTimeClockLib|MediaTekPkg/Library/MT6358RtcLib/MT6358RtcLib.inf
  }