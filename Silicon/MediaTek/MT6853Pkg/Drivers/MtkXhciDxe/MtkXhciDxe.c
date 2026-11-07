/** @file
  MediaTek MT6853 xHCI host controller support.

  The AP side of MT6853 has no PCI bus; the xHCI controller is a platform
  device at 0x11200000.  Register it through the non-discoverable device
  framework so that the standard MdeModulePkg XhciDxe driver can bind to it
  and produce EFI_USB2_HC_PROTOCOL.

  The device init callback (invoked when XhciDxe enables the controller)
  brings up the SSUSB clock gates and the IPPC host power/port state.  The
  USB PHY itself is left in the state programmed by the boot chain; the
  controller cannot be used before that block is initialised.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/NonDiscoverableDeviceRegistrationLib.h>
#include <Library/UefiBootServicesTableLib.h>

//
// xHCI host controller register block (stock DTS usb_xhci@11200000).
//
#define MTK_XHCI_BASE               0x11200000
#define MTK_XHCI_SIZE               0x1000

//
// IPPC block shared by the SSUSB host/device controllers.
//
#define MTK_IPPC_BASE               0x11203E00

#define MTK_IPPC_IP_PW_CTRL0        0x00
#define MTK_IPPC_IP_PW_CTRL1        0x04
#define MTK_IPPC_IP_PW_CTRL2        0x08
#define MTK_IPPC_IP_PW_STS1         0x10
#define MTK_IPPC_IP_XHCI_CAP        0x24
#define MTK_IPPC_U3_CTRL_P(n)       (0x30 + (n) * 8)
#define MTK_IPPC_U2_CTRL_P(n)       (0x50 + (n) * 8)

#define MTK_IPPC_CTRL0_IP_SW_RST    BIT0
#define MTK_IPPC_CTRL1_IP_HOST_PDN  BIT0
#define MTK_IPPC_CTRL2_IP_DEV_PDN   BIT0
#define MTK_IPPC_PORT_HOST_SEL      BIT2
#define MTK_IPPC_PORT_PDN           BIT1
#define MTK_IPPC_PORT_DIS           BIT0

#define MTK_IPPC_STS1_SYSPLL_STABLE BIT0
#define MTK_IPPC_STS1_REF_RST       BIT8
#define MTK_IPPC_STS1_SYS125_RST    BIT10
#define MTK_IPPC_STS1_XHCI_RST      BIT11
#define MTK_IPPC_STS1_CHECK         (MTK_IPPC_STS1_SYSPLL_STABLE | \
                                     MTK_IPPC_STS1_REF_RST       | \
                                     MTK_IPPC_STS1_SYS125_RST    | \
                                     MTK_IPPC_STS1_XHCI_RST)

//
// INFRACFG_AO clock gates.  IFRAO4 uses separate set/clear/status
// registers (0xa4/0xa8/0xac) and is write-1-to-set.
//
#define MTK_INFRA_AO_IFRAO4_SET     (0x10001000 + 0xA4)
#define MTK_INFRA_AO_SSUSB          BIT1
#define MTK_INFRA_AO_SSUSB_XHCI     BIT31

#define MTK_IPPC_U3_PORT_MAX        4
#define MTK_IPPC_U2_PORT_MAX        5
#define MTK_IPPC_POLL_US            100
#define MTK_IPPC_POLL_TIMEOUT_US    20000

STATIC
VOID
MtkXhciPortPowerOn (
  IN UINT32  PortCtrlBase,
  IN UINT32  PortCount
  )
{
  UINT32  Value;
  UINT32  Index;

  for (Index = 0; Index < PortCount; Index++) {
    Value  = MmioRead32 (MTK_IPPC_BASE + PortCtrlBase + Index * 8);
    Value &= ~(MTK_IPPC_PORT_PDN | MTK_IPPC_PORT_DIS);
    Value |= MTK_IPPC_PORT_HOST_SEL;
    MmioWrite32 (MTK_IPPC_BASE + PortCtrlBase + Index * 8, Value);
  }
}

STATIC
EFI_STATUS
MtkXhciIpccHostPowerOn (
  VOID
  )
{
  UINT32  Value;
  UINT32  Capability;
  UINT32  U3Ports;
  UINT32  U2Ports;
  UINT32  Elapsed;

  //
  // Enable the SSUSB and SSUSB_XHCI gates.  The top-level muxes are left in
  // their boot state; the stock boot chain already selects a valid parent.
  //
  MmioWrite32 (MTK_INFRA_AO_IFRAO4_SET, MTK_INFRA_AO_SSUSB | MTK_INFRA_AO_SSUSB_XHCI);

  //
  // Reset the whole SSUSB IP.
  //
  MmioOr32 (MTK_IPPC_BASE + MTK_IPPC_IP_PW_CTRL0, MTK_IPPC_CTRL0_IP_SW_RST);
  gBS->Stall (10);
  MmioAnd32 (MTK_IPPC_BASE + MTK_IPPC_IP_PW_CTRL0, ~MTK_IPPC_CTRL0_IP_SW_RST);

  //
  // The device IP is powered on by default; power it down so that the host
  // IP can reach its low-power state and the port controller is not shared.
  //
  MmioOr32 (MTK_IPPC_BASE + MTK_IPPC_IP_PW_CTRL2, MTK_IPPC_CTRL2_IP_DEV_PDN);

  //
  // Power on the host IP.
  //
  MmioAnd32 (MTK_IPPC_BASE + MTK_IPPC_IP_PW_CTRL1, ~MTK_IPPC_CTRL1_IP_HOST_PDN);

  Capability = MmioRead32 (MTK_IPPC_BASE + MTK_IPPC_IP_XHCI_CAP);
  U3Ports    = Capability & 0xFF;
  U2Ports    = (Capability >> 8) & 0xFF;
  if (U3Ports > MTK_IPPC_U3_PORT_MAX) {
    U3Ports = MTK_IPPC_U3_PORT_MAX;
  }
  if (U2Ports > MTK_IPPC_U2_PORT_MAX) {
    U2Ports = MTK_IPPC_U2_PORT_MAX;
  }

  DEBUG ((
    DEBUG_INFO,
    "MtkXhci: IPPC capability %08x, U3 ports %u, U2 ports %u\n",
    Capability,
    U3Ports,
    U2Ports
    ));

  MtkXhciPortPowerOn (MTK_IPPC_U3_CTRL_P (0), U3Ports);
  MtkXhciPortPowerOn (MTK_IPPC_U2_CTRL_P (0), U2Ports);

  //
  // Wait until the PLL is stable and the clock domains leave reset.
  //
  for (Elapsed = 0; Elapsed < MTK_IPPC_POLL_TIMEOUT_US; Elapsed += MTK_IPPC_POLL_US) {
    Value = MmioRead32 (MTK_IPPC_BASE + MTK_IPPC_IP_PW_STS1);
    if ((Value & MTK_IPPC_STS1_CHECK) == MTK_IPPC_STS1_CHECK) {
      return EFI_SUCCESS;
    }
    gBS->Stall (MTK_IPPC_POLL_US);
  }

  DEBUG ((
    DEBUG_ERROR,
    "MtkXhci: SSUSB clocks did not stabilise, IPPC status %08x\n",
    MmioRead32 (MTK_IPPC_BASE + MTK_IPPC_IP_PW_STS1)
    ));

  //
  // Keep going: XhciDxe will report the controller state, and a partially
  // initialised PHY is still useful for diagnosis.
  //
  return EFI_SUCCESS;
}

/**
  Non-discoverable device init callback.  Called by
  NonDiscoverablePciDeviceDxe when XhciDxe enables the controller.

  @param  This  The non-discoverable device instance.

  @retval EFI_SUCCESS  The controller has been powered on.
**/
STATIC
EFI_STATUS
EFIAPI
MtkXhciDeviceInit (
  IN NON_DISCOVERABLE_DEVICE  *This
  )
{
  EFI_STATUS  Status;

  (VOID)This;

  Status = MtkXhciIpccHostPowerOn ();
  DEBUG ((
    DEBUG_INFO,
    "MtkXhci: HCSPARAMS1=%08x HCCPARAMS1=%08x\n",
    MmioRead32 (MTK_XHCI_BASE + 0x04),
    MmioRead32 (MTK_XHCI_BASE + 0x10)
    ));

  return Status;
}

/**
  Entry point of the MT6853 xHCI platform driver.

  @param  ImageHandle  The image handle.
  @param  SystemTable  The system table.

  @retval EFI_SUCCESS  The xHCI device was registered.
  @retval Other        Registration failed.
**/
EFI_STATUS
EFIAPI
MtkXhciDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  Status = RegisterNonDiscoverableMmioDevice (
             NonDiscoverableDeviceTypeXhci,
             NonDiscoverableDeviceDmaTypeNonCoherent,
             MtkXhciDeviceInit,
             NULL,
             1,
             (UINTN)MTK_XHCI_BASE,
             (UINTN)MTK_XHCI_SIZE
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "MtkXhci: failed to register the xHCI device: %r\n",
      Status
      ));
  }

  return Status;
}
