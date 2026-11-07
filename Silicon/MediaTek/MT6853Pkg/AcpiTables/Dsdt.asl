/** @file
  DSDT for MediaTek MT6853 (Xiaomi cannon).

  This is deliberately a small, hardware-accurate namespace:

    - One ACPI0007 processor device per core.  Windows requires processors to
      be enumerated in the ACPI namespace and each _UID must match the
      AcpiProcessorUid in the MADT GICC entry.
    - UART0, the AP debug UART (also described by SPCR/DBG2).
    - The xHCI host controller, which Windows can drive with its inbox
      USBXHCI driver when it is advertised through the PNP0D10 compatible ID.

  Devices that have no Windows driver (UFS, eMMC, display, PMIC, GPIO) are
  intentionally not described yet; bogus resources are worse than no device.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "MTK", "MT6853", 1)
{
  Scope (\_SB)
  {
    //
    // Processor devices.  UID order matches Madt.aslc.
    //
    Device (CPU0) { Name (_HID, "ACPI0007") Name (_UID, Zero) Name (_STA, 0x0F) }
    Device (CPU1) { Name (_HID, "ACPI0007") Name (_UID, 1) Name (_STA, 0x0F) }
    Device (CPU2) { Name (_HID, "ACPI0007") Name (_UID, 2) Name (_STA, 0x0F) }
    Device (CPU3) { Name (_HID, "ACPI0007") Name (_UID, 3) Name (_STA, 0x0F) }
    Device (CPU4) { Name (_HID, "ACPI0007") Name (_UID, 4) Name (_STA, 0x0F) }
    Device (CPU5) { Name (_HID, "ACPI0007") Name (_UID, 5) Name (_STA, 0x0F) }
    Device (CPU6) { Name (_HID, "ACPI0007") Name (_UID, 6) Name (_STA, 0x0F) }
    Device (CPU7) { Name (_HID, "ACPI0007") Name (_UID, 7) Name (_STA, 0x0F) }

    //
    // AP UART0 (MT6577-compatible 16550).  IRQ 141 = GIC SPI 109 + 32.
    //
    Device (URT0)
    {
      Name (_HID, "MTK0001")
      Name (_CID, "PNP0501")
      Name (_UID, Zero)
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11002000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, , , ) { 141 }
      })
    }

    //
    // USB xHCI host controller.  IRQ 129 = GIC SPI 97 + 32.
    //
    Device (XHCI)
    {
      Name (_HID, "MTK0002")
      Name (_CID, "PNP0D10")
      Name (_UID, Zero)
      // The stock DTS does not mark the controller dma-coherent, so DMA is
      // non-coherent; Windows must perform the cache maintenance itself.
      Name (_CCA, Zero)
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11200000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, , , ) { 129 }
      })
    }
  }
}
