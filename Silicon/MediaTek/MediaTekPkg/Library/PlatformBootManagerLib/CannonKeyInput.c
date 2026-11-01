/** @file
  Cannon standalone key input.

  Replaces the MediaTek KeypadDxe stack, which does not manage to get its
  SimpleTextIn attached to ConSplitter on this platform. This implementation
  owns its SimpleTextIn/SimpleTextInputEx and polls the hardware from a
  periodic timer, so it does not depend on interrupts being delivered to the
  keypad driver.

  Key map (empirically verified):
    Volume Up:   KPD KP_MEM1 @0x10010004, bit0, 0=pressed
    Volume Down: KPD KP_MEM1 @0x10010004, bit1, 0=pressed
    Power key:   PMIC TOPSTATUS @0x2a (via Pwrap->Read16), bit1, 0=pressed

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimpleTextInEx.h>
#include <Protocol/MtkPmicWrapper.h>
#include <Guid/ConsoleInDevice.h>

#define KPD_BASE        0x10010000
#define KPD_MEM1_OFFSET 0x04

#define KEY_QUEUE_SIZE  16
#define POLL_PERIOD     500000     // 50 ms, in 100 ns units

//
// Key queue: simple ring buffer
//
typedef struct {
  EFI_KEY_DATA  Queue[KEY_QUEUE_SIZE];
  UINTN         Head;
  UINTN         Tail;
} KEY_QUEUE;

typedef struct {
  LIST_ENTRY               Link;
  EFI_KEY_DATA             KeyData;
  EFI_KEY_NOTIFY_FUNCTION  Function;
} CANNON_KEY_NOTIFY;

//
// Device path for our virtual key input device
//
#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH        VendorDevicePath;
  EFI_DEVICE_PATH_PROTOCOL  End;
} CANNON_KEY_DEVICE_PATH;
#pragma pack()

STATIC CANNON_KEY_DEVICE_PATH mCannonKeyDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      { (UINT8)sizeof(VENDOR_DEVICE_PATH), 0 }
    },
    { 0x1a2b3c4d, 0x5e6f, 0x4a5b, { 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff } }
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    { sizeof(EFI_DEVICE_PATH_PROTOCOL), 0 }
  }
};

//
// Private data
//
typedef struct {
  UINT32                             Signature;
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL     SimpleTextIn;
  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  SimpleTextInEx;
  EFI_EVENT                          WaitForKeyEvent;
  EFI_EVENT                          PollTimerEvent;
  EFI_HANDLE                         Handle;
  LIST_ENTRY                         NotifyList;
  KEY_QUEUE                          KeyQueue;
  BOOLEAN                            PrevState[3];   // [0]=VolUp [1]=VolDown [2]=Power
  MTK_PWRAP                          *Pwrap;
} CANNON_KEY_PRIVATE;

#define CANNON_KEY_PRIVATE_SIGNATURE  SIGNATURE_32('C','K','P','D')

#define CANNON_KEY_PRIVATE_FROM_TEXT_IN(a)  \
  CR(a, CANNON_KEY_PRIVATE, SimpleTextIn, CANNON_KEY_PRIVATE_SIGNATURE)
#define CANNON_KEY_PRIVATE_FROM_TEXT_IN_EX(a)  \
  CR(a, CANNON_KEY_PRIVATE, SimpleTextInEx, CANNON_KEY_PRIVATE_SIGNATURE)

//
// Keys we emit
//
STATIC EFI_KEY_DATA mKeyVolUp   = { { SCAN_UP,   CHAR_NULL } };
STATIC EFI_KEY_DATA mKeyVolDown = { { SCAN_DOWN, CHAR_NULL } };
STATIC EFI_KEY_DATA mKeyPower   = { { SCAN_NULL, CHAR_CARRIAGE_RETURN } };

STATIC
VOID
KeyQueuePush (
  IN KEY_QUEUE    *Queue,
  IN EFI_KEY_DATA *KeyData
  )
{
  Queue->Queue[Queue->Tail] = *KeyData;
  Queue->Tail = (Queue->Tail + 1) % KEY_QUEUE_SIZE;
  if (Queue->Tail == Queue->Head) {
    Queue->Head = (Queue->Head + 1) % KEY_QUEUE_SIZE;
  }
}

STATIC
BOOLEAN
KeyQueuePop (
  IN  KEY_QUEUE    *Queue,
  OUT EFI_KEY_DATA *KeyData
  )
{
  if (Queue->Head == Queue->Tail) {
    return FALSE;
  }

  *KeyData = Queue->Queue[Queue->Head];
  Queue->Head = (Queue->Head + 1) % KEY_QUEUE_SIZE;
  return TRUE;
}

STATIC
BOOLEAN
KeyQueueEmpty (
  IN KEY_QUEUE *Queue
  )
{
  return (BOOLEAN)(Queue->Head == Queue->Tail);
}

//
// Read the three keys and return their current pressed state.
//
STATIC
VOID
CannonKeyReadState (
  IN  CANNON_KEY_PRIVATE *Private,
  OUT BOOLEAN            *State
  )
{
  UINT16 Mem1;

  Mem1 = MmioRead16 (KPD_BASE + KPD_MEM1_OFFSET);
  State[0] = (BOOLEAN)((Mem1 & (1U << 0)) == 0);
  State[1] = (BOOLEAN)((Mem1 & (1U << 1)) == 0);

  State[2] = FALSE;
  if (Private->Pwrap == NULL) {
    gBS->LocateProtocol (
           &gMediaTekPmicWrapperProtocolGuid,
           NULL,
           (VOID **)&Private->Pwrap
           );
  }

  if (Private->Pwrap != NULL) {
    UINT16 TopStatus = 0;

    Private->Pwrap->Read16 (0x2a, &TopStatus);
    State[2] = (BOOLEAN)((TopStatus & (1U << 1)) == 0);
  }
}

STATIC
VOID
CannonKeyDispatchNotify (
  IN CANNON_KEY_PRIVATE *Private,
  IN EFI_KEY_DATA       *KeyData
  )
{
  LIST_ENTRY        *Link;
  CANNON_KEY_NOTIFY *Notify;

  for (Link = GetFirstNode (&Private->NotifyList);
       !IsNull (&Private->NotifyList, Link);
       Link = GetNextNode (&Private->NotifyList, Link))
  {
    Notify = BASE_CR (Link, CANNON_KEY_NOTIFY, Link);
    if ((Notify->KeyData.Key.ScanCode == KeyData->Key.ScanCode) &&
        (Notify->KeyData.Key.UnicodeChar == KeyData->Key.UnicodeChar))
    {
      Notify->Function (KeyData);
    }
  }
}

//
// Periodic timer: poll the hardware, queue press edges, wake WaitForKey.
// Runs at TPL_CALLBACK from the timer interrupt, so it must stay short.
//
STATIC
VOID
EFIAPI
CannonKeyPollTimer (
  IN EFI_EVENT Event,
  IN VOID      *Context
  )
{
  CANNON_KEY_PRIVATE *Private;
  BOOLEAN            CurState[3];
  UINTN              Index;

  Private = (CANNON_KEY_PRIVATE *)Context;

  CannonKeyReadState (Private, CurState);

  for (Index = 0; Index < 3; Index++) {
    if (CurState[Index] && !Private->PrevState[Index]) {
      EFI_KEY_DATA *PressedKey;

      switch (Index) {
        case 0:
          PressedKey = &mKeyVolUp;
          break;
        case 1:
          PressedKey = &mKeyVolDown;
          break;
        default:
          PressedKey = &mKeyPower;
          break;
      }

      KeyQueuePush (&Private->KeyQueue, PressedKey);
      CannonKeyDispatchNotify (Private, PressedKey);
    }

    Private->PrevState[Index] = CurState[Index];
  }

  if (!KeyQueueEmpty (&Private->KeyQueue)) {
    gBS->SignalEvent (Private->WaitForKeyEvent);
  }
}

//
// WaitForKey notify callback: runs when WaitForEvent/CheckEvent is called.
// Signal only if data is already queued; the timer signals the event as soon
// as a key arrives, so no busy-waiting is needed here.
//
STATIC
VOID
EFIAPI
CannonKeyWaitForKeyCallback (
  IN EFI_EVENT Event,
  IN VOID      *Context
  )
{
  CANNON_KEY_PRIVATE *Private;

  Private = (CANNON_KEY_PRIVATE *)Context;
  if (!KeyQueueEmpty (&Private->KeyQueue)) {
    gBS->SignalEvent (Event);
  }
}

//
// SimpleTextIn implementation
//
STATIC
EFI_STATUS
EFIAPI
CannonKeyReset (
  IN EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This,
  IN BOOLEAN                        ExtendedVerification
  )
{
  CANNON_KEY_PRIVATE *Private;

  Private = CANNON_KEY_PRIVATE_FROM_TEXT_IN (This);
  Private->KeyQueue.Head = 0;
  Private->KeyQueue.Tail = 0;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
CannonKeyReadKeyStroke (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This,
  OUT EFI_INPUT_KEY                  *Key
  )
{
  CANNON_KEY_PRIVATE *Private;
  EFI_KEY_DATA       KeyData;

  Private = CANNON_KEY_PRIVATE_FROM_TEXT_IN (This);
  if (KeyQueuePop (&Private->KeyQueue, &KeyData)) {
    *Key = KeyData.Key;
    return EFI_SUCCESS;
  }

  return EFI_NOT_READY;
}

//
// SimpleTextInEx implementation
//
STATIC
EFI_STATUS
EFIAPI
CannonKeyResetEx (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This,
  IN BOOLEAN                           ExtendedVerification
  )
{
  CANNON_KEY_PRIVATE *Private;

  Private = CANNON_KEY_PRIVATE_FROM_TEXT_IN_EX (This);
  Private->KeyQueue.Head = 0;
  Private->KeyQueue.Tail = 0;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
CannonKeyReadKeyStrokeEx (
  IN  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This,
  OUT EFI_KEY_DATA                      *KeyData
  )
{
  CANNON_KEY_PRIVATE *Private;

  Private = CANNON_KEY_PRIVATE_FROM_TEXT_IN_EX (This);
  if (KeyQueuePop (&Private->KeyQueue, KeyData)) {
    return EFI_SUCCESS;
  }

  return EFI_NOT_READY;
}

STATIC
EFI_STATUS
EFIAPI
CannonKeySetState (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This,
  IN EFI_KEY_TOGGLE_STATE              *KeyToggleState
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
CannonKeyRegisterKeyNotify (
  IN  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This,
  IN  EFI_KEY_DATA                      *KeyData,
  IN  EFI_KEY_NOTIFY_FUNCTION           KeyNotificationFunction,
  OUT VOID                              **NotifyHandle
  )
{
  CANNON_KEY_PRIVATE *Private;
  CANNON_KEY_NOTIFY  *Notify;

  if ((KeyData == NULL) || (KeyNotificationFunction == NULL) || (NotifyHandle == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  Private = CANNON_KEY_PRIVATE_FROM_TEXT_IN_EX (This);

  Notify = AllocateZeroPool (sizeof (CANNON_KEY_NOTIFY));
  if (Notify == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  CopyMem (&Notify->KeyData, KeyData, sizeof (EFI_KEY_DATA));
  Notify->Function = KeyNotificationFunction;
  InsertTailList (&Private->NotifyList, &Notify->Link);

  *NotifyHandle = Notify;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
CannonKeyUnregisterKeyNotify (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This,
  IN VOID                              *NotificationData
  )
{
  CANNON_KEY_PRIVATE *Private;
  CANNON_KEY_NOTIFY  *Notify;
  LIST_ENTRY         *Link;

  if (NotificationData == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Private = CANNON_KEY_PRIVATE_FROM_TEXT_IN_EX (This);
  for (Link = GetFirstNode (&Private->NotifyList);
       !IsNull (&Private->NotifyList, Link);
       Link = GetNextNode (&Private->NotifyList, Link))
  {
    Notify = BASE_CR (Link, CANNON_KEY_NOTIFY, Link);
    if (Notify == (CANNON_KEY_NOTIFY *)NotificationData) {
      RemoveEntryList (&Notify->Link);
      FreePool (Notify);
      return EFI_SUCCESS;
    }
  }

  return EFI_INVALID_PARAMETER;
}

STATIC CANNON_KEY_PRIVATE *mKeyPrivate = NULL;

//
// Re-assert the system console input after the console connect pass, in case
// ConSplitter installed its own instance on top of ours.
//
VOID
CannonKeyInputEnsureConIn (
  VOID
  )
{
  if (mKeyPrivate != NULL) {
    gST->ConsoleInHandle = mKeyPrivate->Handle;
    gST->ConIn           = &mKeyPrivate->SimpleTextIn;
  }
}

//
// Public init function, called from PlatformBootManagerBeforeConsole so the
// hotkey service (started right after) registers its key options on us.
//
VOID
CannonKeyInputInit (
  VOID
  )
{
  EFI_STATUS          Status;
  CANNON_KEY_PRIVATE  *Private;
  EFI_HANDLE          Handle;

  Handle  = NULL;
  Private = AllocateZeroPool (sizeof (CANNON_KEY_PRIVATE));
  if (Private == NULL) {
    return;
  }

  Private->Signature = CANNON_KEY_PRIVATE_SIGNATURE;

  Private->SimpleTextIn.Reset         = CannonKeyReset;
  Private->SimpleTextIn.ReadKeyStroke = CannonKeyReadKeyStroke;

  Private->SimpleTextInEx.Reset               = CannonKeyResetEx;
  Private->SimpleTextInEx.ReadKeyStrokeEx     = CannonKeyReadKeyStrokeEx;
  Private->SimpleTextInEx.SetState            = CannonKeySetState;
  Private->SimpleTextInEx.RegisterKeyNotify   = CannonKeyRegisterKeyNotify;
  Private->SimpleTextInEx.UnregisterKeyNotify = CannonKeyUnregisterKeyNotify;

  Private->PrevState[0] = FALSE;
  Private->PrevState[1] = FALSE;
  Private->PrevState[2] = FALSE;
  InitializeListHead (&Private->NotifyList);

  // Seed the state so a key held during boot does not look like a new press.
  CannonKeyReadState (Private, Private->PrevState);

  Status = gBS->CreateEvent (
                  EVT_NOTIFY_WAIT,
                  TPL_NOTIFY,
                  CannonKeyWaitForKeyCallback,
                  Private,
                  &Private->WaitForKeyEvent
                  );
  if (EFI_ERROR (Status)) {
    FreePool (Private);
    return;
  }

  Private->SimpleTextIn.WaitForKey     = Private->WaitForKeyEvent;
  Private->SimpleTextInEx.WaitForKeyEx = Private->WaitForKeyEvent;

  Status = gBS->CreateEvent (
                  EVT_TIMER | EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  CannonKeyPollTimer,
                  Private,
                  &Private->PollTimerEvent
                  );
  if (EFI_ERROR (Status)) {
    gBS->CloseEvent (Private->WaitForKeyEvent);
    FreePool (Private);
    return;
  }

  gBS->SetTimer (Private->PollTimerEvent, TimerPeriodic, POLL_PERIOD);

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gEfiSimpleTextInProtocolGuid,
                  &Private->SimpleTextIn,
                  &gEfiSimpleTextInputExProtocolGuid,
                  &Private->SimpleTextInEx,
                  &gEfiDevicePathProtocolGuid,
                  &mCannonKeyDevicePath,
                  &gEfiConsoleInDeviceGuid,
                  NULL,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    gBS->SetTimer (Private->PollTimerEvent, TimerCancel, 0);
    gBS->CloseEvent (Private->PollTimerEvent);
    gBS->CloseEvent (Private->WaitForKeyEvent);
    FreePool (Private);
    return;
  }

  Private->Handle = Handle;
  mKeyPrivate     = Private;

  gBS->ConnectController (Handle, NULL, NULL, TRUE);

  //
  // ConSplitter does not manage to attach the keypad on this platform, so make
  // the system console input point at this instance directly. Everything that
  // reads gST->ConIn (BDS hotkeys, UiApp, Shell) then gets our key events.
  //
  gST->ConsoleInHandle = Handle;
  gST->ConIn           = &Private->SimpleTextIn;

  DEBUG ((DEBUG_ERROR, "CannonKeyInput: timer-based input installed\n"));
}
