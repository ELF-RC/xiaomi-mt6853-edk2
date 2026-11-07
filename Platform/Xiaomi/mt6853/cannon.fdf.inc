# cannon.fdf.inc - device-specific DXE components
#
# Only modules listed here land in the FV.  Apriori.fdf.inc fixes dispatch
# order only; it does not add anything to the image.

  # Display: GOP consumed by GraphicsConsole/UiApp/Shell.  PrePi panel output
  # is produced separately by FrameBufferSerialPortLib.
  INF MediaTekPkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf

  # PMIC chain: PmicWrapperDxe (Depex TRUE) publishes the wrapper protocol,
  # MT6358PmicDxe publishes the MT6358 protocol used by MT6358RtcLib.
  # MT6853 carries MT6359P, which the MT6358 driver covers.
  INF MediaTekPkg/Drivers/PmicWrapperDxe/PmicWrapperDxe.inf
  INF MediaTekPkg/Drivers/MT6358PmicDxe/MT6358PmicDxe.inf

  # GPIO (the keypad is handled by the standalone CannonKeyInput)
  INF MediaTekPkg/Drivers/MtkGpioDxe/MtkGpioDxe.inf

  # Watchdogs
  INF MdeModulePkg/Universal/WatchdogTimerDxe/WatchdogTimer.inf
  INF MediaTekPkg/Drivers/WatchDogDxe/WatchDogDxe.inf

  # ACPI support
  INF MdeModulePkg/Universal/Acpi/AcpiTableDxe/AcpiTableDxe.inf
  INF MdeModulePkg/Universal/Acpi/AcpiPlatformDxe/AcpiPlatformDxe.inf
  INF MdeModulePkg/Universal/Acpi/BootGraphicsResourceTableDxe/BootGraphicsResourceTableDxe.inf
  INF RuleOverride = ACPITABLE MT6853Pkg/AcpiTables/AcpiTables.inf

  # Console stack required before BdsDxe starts the hotkey service
  INF EmbeddedPkg/SimpleTextInOutSerial/SimpleTextInOutSerial.inf
  INF MdeModulePkg/Universal/Console/ConPlatformDxe/ConPlatformDxe.inf
  INF MdeModulePkg/Universal/Console/ConSplitterDxe/ConSplitterDxe.inf
  INF MdeModulePkg/Universal/Console/GraphicsConsoleDxe/GraphicsConsoleDxe.inf
  INF MdeModulePkg/Universal/Console/TerminalDxe/TerminalDxe.inf

  # RamDisk (generic + MediaTek)
  INF MdeModulePkg/Universal/Disk/RamDiskDxe/RamDiskDxe.inf
  INF MediaTekPkg/Drivers/RamDiskDxe/RamDiskDxe.inf

  # UEFI Shell for on-device debugging
  INF ShellPkg/Application/Shell/Shell.inf
