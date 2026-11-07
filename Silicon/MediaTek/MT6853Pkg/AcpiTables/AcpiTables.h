/** @file
  Common ACPI table header definitions for MediaTek MT6853.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef __MTK_ACPI_TABLES_H__
#define __MTK_ACPI_TABLES_H__

#define EFI_ACPI_MTK_OEM_ID            'M','T','K',' ',' ',' '
#define EFI_ACPI_MTK_OEM_TABLE_ID      SIGNATURE_64 ('M','T','6','8','5','3',' ',' ')
#define EFI_ACPI_MTK_OEM_REVISION      0x00000001
#define EFI_ACPI_MTK_CREATOR_ID        SIGNATURE_32 ('M','T','K',' ')
#define EFI_ACPI_MTK_CREATOR_REVISION  0x00000001

//
// AP UART0: MT6577-compatible 16550, stock DTS serial@11002000.
// GIC GSIV = SPI 109 + 32.
//
#define MTK_UART0_BASE                 0x11002000
#define MTK_UART0_LENGTH               0x1000
#define MTK_UART0_GSIV                 141

//
// xHCI: stock DTS usb_xhci@11200000.
// GIC GSIV = SPI 97 + 32.
//
#define MTK_XHCI_BASE                  0x11200000
#define MTK_XHCI_LENGTH                0x1000
#define MTK_XHCI_GSIV                  129

#define MTK_ACPI_HEADER(Signature, Type, Revision) {              \
    Signature,                      /* UINT32  Signature */       \
    sizeof (Type),                  /* UINT32  Length */          \
    Revision,                       /* UINT8   Revision */        \
    0,                              /* UINT8   Checksum */        \
    { EFI_ACPI_MTK_OEM_ID },        /* UINT8   OemId[6] */        \
    EFI_ACPI_MTK_OEM_TABLE_ID,      /* UINT64  OemTableId */      \
    EFI_ACPI_MTK_OEM_REVISION,      /* UINT32  OemRevision */     \
    EFI_ACPI_MTK_CREATOR_ID,        /* UINT32  CreatorId */       \
    EFI_ACPI_MTK_CREATOR_REVISION   /* UINT32  CreatorRevision */ \
  }

#endif
