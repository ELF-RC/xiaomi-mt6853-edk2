#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BitmapLib.h>
#include <Library/KeypadDeviceImplLib.h>
#include <Library/UefiLib.h>
#include <Library/IoLib.h>
#include <Library/DebugLib.h>
#include <Protocol/MtkGpio.h>
#include <Protocol/MT6358Pmic.h>
#include <Protocol/KeypadDevice.h>

typedef enum {
  KEY_DEVICE_TYPE_UNKNOWN,
  KEY_DEVICE_TYPE_LEGACY,
  KEY_DEVICE_TYPE_PMIC,
  KEY_DEVICE_TYPE_KPD
} KEY_DEVICE_TYPE;

typedef struct {
  KEY_CONTEXT     EfiKeyContext;
  BOOLEAN         IsValid;
  KEY_DEVICE_TYPE DeviceType;
  UINT32   Gpio;
  UINT32   Button;
  BOOLEAN ActiveLow;
} KEY_CONTEXT_PRIVATE;

MTK_GPIO *MtkGpio;
MT6358_PMIC *MtkPmic;

UINTN gBitmapScanCodes[BITMAP_NUM_WORDS(0x18)]    = {0};
UINTN gBitmapUnicodeChars[BITMAP_NUM_WORDS(0x7f)] = {0};


EFI_KEY_DATA gKeyDataPowerDown = {.Key = {
                                      .UnicodeChar = (CHAR16)'s',
                                  }};

EFI_KEY_DATA gKeyDataPowerUp = {.Key = {
                                    .UnicodeChar = (CHAR16)'e',
                                }};

EFI_KEY_DATA gKeyDataPowerLongpress = {.Key = {
                                           .UnicodeChar = (CHAR16)' ',
                                       }};


#define MS2NS(ms) (((UINT64)(ms)) * 1000000ULL)

STATIC inline VOID
KeySetState(UINT16 ScanCode, CHAR16 UnicodeChar, BOOLEAN Value)
{
  if (ScanCode && ScanCode < 0x18) {
    if (Value)
      BitmapSet(gBitmapScanCodes, ScanCode);
    else
      BitmapClear(gBitmapScanCodes, ScanCode);
  }

  if (UnicodeChar && UnicodeChar < 0x7f) {
    if (Value)
      BitmapSet(gBitmapUnicodeChars, ScanCode);
    else
      BitmapClear(gBitmapUnicodeChars, ScanCode);
  }
}

STATIC inline BOOLEAN KeyGetState(UINT16 ScanCode, CHAR16 UnicodeChar)
{
  if (ScanCode && ScanCode < 0x18) {
    if (!BitmapTest(gBitmapScanCodes, ScanCode))
      return FALSE;
  }

  if (UnicodeChar && UnicodeChar < 0x7f) {
    if (!BitmapTest(gBitmapUnicodeChars, ScanCode))
      return FALSE;
  }

  return TRUE;
}

STATIC inline VOID LibKeyInitializeKeyContext(KEY_CONTEXT *Context)
{
  SetMem(&Context->KeyData, sizeof(Context->KeyData), 0);
  Context->Time      = 0;
  Context->State     = KEYSTATE_RELEASED;
  Context->Repeat    = FALSE;
  Context->Longpress = FALSE;
}

STATIC inline VOID LibKeyUpdateKeyStatus(
    KEY_CONTEXT *Context, KEYPAD_RETURN_API *KeypadReturnApi, BOOLEAN IsPressed,
    UINT64 Delta)
{
  // keep track of the actual state
  KeySetState(
      Context->KeyData.Key.ScanCode, Context->KeyData.Key.UnicodeChar,
      IsPressed);

  // update key time
  Context->Time += Delta;

  switch (Context->State) {
  case KEYSTATE_RELEASED:
    if (IsPressed) {
      // change to pressed
      Context->Time  = 0;
      Context->State = KEYSTATE_PRESSED;
    }
    break;

  case KEYSTATE_PRESSED:
    if (IsPressed) {
      // keyrepeat
      if (Context->Repeat && Context->Time >= MS2NS(200)) {
        KeypadReturnApi->PushEfikeyBufTail(KeypadReturnApi, &Context->KeyData);
        Context->Time   = 0;
        Context->Repeat = TRUE;
      }

      else if (!Context->Longpress && Context->Time >= MS2NS(500)) {
        // POWER, handle key combos
        if (Context->KeyData.Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
          if (KeyGetState(SCAN_DOWN, 0)) {
            // report 's'
            KeypadReturnApi->PushEfikeyBufTail(
                KeypadReturnApi, &gKeyDataPowerDown);
          }
          else if (KeyGetState(SCAN_UP, 0)) {
            // report 'e'
            KeypadReturnApi->PushEfikeyBufTail(
                KeypadReturnApi, &gKeyDataPowerUp);
          }
          else {
            // report spacebar
            KeypadReturnApi->PushEfikeyBufTail(
                KeypadReturnApi, &gKeyDataPowerLongpress);
          }
        }

        // post first keyrepeat event
        else {
          // only start keyrepeat if we're not doing a combo
          if (!KeyGetState(0, CHAR_CARRIAGE_RETURN)) {
            KeypadReturnApi->PushEfikeyBufTail(
                KeypadReturnApi, &Context->KeyData);
            Context->Time   = 0;
            Context->Repeat = TRUE;
          }
        }

        Context->Longpress = TRUE;
      }
    }

    else {
      // keyrelease; report event if not a longpress
      if (!Context->Longpress) {
        KeypadReturnApi->PushEfikeyBufTail(
            KeypadReturnApi, &Context->KeyData);
      }

      Context->Time      = 0;
      Context->Repeat    = FALSE;
      Context->Longpress = FALSE;
      Context->State     = KEYSTATE_RELEASED;
    }
    break;

  case KEYSTATE_LONGPRESS_RELEASE:
    // change to released
    Context->Time      = 0;
    Context->Repeat    = FALSE;
    Context->Longpress = FALSE;
    Context->State     = KEYSTATE_RELEASED;
    break;

  default:
    ASSERT(FALSE);
    break;
  }
}

STATIC KEY_CONTEXT_PRIVATE KeyContextVolumeDown;
STATIC KEY_CONTEXT_PRIVATE KeyContextVolumeUp;
STATIC KEY_CONTEXT_PRIVATE KeyContextPower;

STATIC KEY_CONTEXT_PRIVATE *KeyList[] = { &KeyContextVolumeDown, &KeyContextVolumeUp, &KeyContextPower };

STATIC
VOID KeypadInitializeKeyContextPrivate(KEY_CONTEXT_PRIVATE *Context)
{
  Context->IsValid     = FALSE;
  Context->Gpio        = 0;
  Context->DeviceType  = KEY_DEVICE_TYPE_UNKNOWN;
  Context->ActiveLow   = FALSE;
}

STATIC
KEY_CONTEXT_PRIVATE *KeypadKeyCodeToKeyContext(UINT32 KeyCode)
{
  if (KeyCode == 114)
    return &KeyContextVolumeDown;
  else if (KeyCode == 115)
    return &KeyContextVolumeUp;
  else if (KeyCode == 116)
    return &KeyContextPower;
  else
    return NULL;
}

RETURN_STATUS
EFIAPI
KeypadDeviceImplConstructor(VOID)
{
  UINTN                Index;
  KEY_CONTEXT_PRIVATE *StaticContext;
  EFI_STATUS           Status;
  BOOLEAN PmicFail = FALSE;
  BOOLEAN GpioFail = FALSE;

  Status = gBS->LocateProtocol (&gMtkGpioProtocolGuid, NULL, (VOID **)&MtkGpio);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "KeypadDeviceImplLib: Failed to locate gpio protocol, Status = %r\n", Status));
    GpioFail = TRUE;
  }
  Status = gBS->LocateProtocol (&gMediaTekMT6358PmicProtocolGuid, NULL, (VOID **)&MtkPmic);
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_ERROR, "KeypadDeviceImplLib: Failed to locate pmic protocol, Status = %r\n", Status));
    PmicFail = TRUE;
  }

  // Reset all keys
  for (Index = 0; Index < (sizeof(KeyList) / sizeof(KeyList[0])); Index++) {
    KeypadInitializeKeyContextPrivate(KeyList[Index]);
  }

  // === CANNON KEY ROUTING (empirically verified by LK-hold probe) ===
  // Power key: PMIC TOPSTATUS @0x2a bit1, 0=pressed (existing driver works)
  // Volume Up: SoC KPD KP_MEM1 @0x10010004 bit0, 0=pressed
  // Volume Down: SoC KPD KP_MEM1 @0x10010004 bit1, 0=pressed
  // The previous code mapped VolUp to PMIC HomeButtonDebounce (wrong - cannon
  // has no home key, that bit is floating) and disabled VolDown entirely.

  // Volume Up -> KPD matrix bit0
  StaticContext              = KeypadKeyCodeToKeyContext(115);
  StaticContext->DeviceType  = KEY_DEVICE_TYPE_KPD;
  StaticContext->Button      = 0;  // KPD MEM1 bit index
  StaticContext->IsValid     = TRUE;

  // Volume Down -> KPD matrix bit1
  StaticContext              = KeypadKeyCodeToKeyContext(114);
  StaticContext->DeviceType  = KEY_DEVICE_TYPE_KPD;
  StaticContext->Button      = 1;  // KPD MEM1 bit index
  StaticContext->IsValid     = TRUE;

  // Power key -> PMIC TOPSTATUS bit1 (only if PMIC is available)
  if (!PmicFail) {
    StaticContext              = KeypadKeyCodeToKeyContext(116);
    StaticContext->DeviceType  = KEY_DEVICE_TYPE_PMIC;
    StaticContext->Button      = 1;
    StaticContext->IsValid     = TRUE;
  }

  return RETURN_SUCCESS;
}

EFI_STATUS EFIAPI KeypadDeviceImplReset(KEYPAD_DEVICE_PROTOCOL *This)
{
  LibKeyInitializeKeyContext(&KeyContextVolumeDown.EfiKeyContext);
  KeyContextVolumeDown.EfiKeyContext.KeyData.Key.ScanCode = SCAN_DOWN;

  LibKeyInitializeKeyContext(&KeyContextVolumeUp.EfiKeyContext);
  KeyContextVolumeUp.EfiKeyContext.KeyData.Key.ScanCode = SCAN_UP;

  LibKeyInitializeKeyContext(&KeyContextPower.EfiKeyContext);
  KeyContextPower.EfiKeyContext.KeyData.Key.UnicodeChar = CHAR_CARRIAGE_RETURN;

  return EFI_SUCCESS;
}

// Lazy PMIC re-bind, driven from the GetKeys poll (called continuously by
// KeypadDxe's timer during the BDS "Press any side button" wait).
//
// Rationale: KeypadDeviceImplConstructor() runs ONCE at driver load and does a
// single LocateProtocol(gMediaTekMT6358PmicProtocolGuid). If MT6358PmicDxe has
// not dispatched yet at that instant (dispatch-order race) the keys are left
// IsValid=FALSE forever, even though the PMIC protocol appears moments later.
// The one-shot early DEBUG lines also scroll out of the 25-row console band,
// so we could not see whether the protocol was really missing or just late.
//
// This retry, living in the poll loop, both DIAGNOSES and FIXES:
//   - protocol present  -> bind side keys now (repairs a late-dispatch race)
//   - protocol absent   -> log "still Not Found" ONCE at the bottom of the band
//                          (proves PmicWrapper init_done failed / MT6358PmicDxe
//                           never dispatched)
// Logging is one-shot (mPmicBindLogged) so the frequent poll never floods.
STATIC BOOLEAN mPmicBindLogged = FALSE;

STATIC
VOID
TryBindPmicKeys (VOID)
{
  EFI_STATUS           Status;
  KEY_CONTEXT_PRIVATE *StaticContext;

  if (MtkPmic != NULL)
    return; // already bound

  Status = gBS->LocateProtocol (&gMediaTekMT6358PmicProtocolGuid, NULL, (VOID **)&MtkPmic);
  if (EFI_ERROR (Status)) {
    MtkPmic = NULL;
    if (!mPmicBindLogged) {
      // Protocol absent => PmicWrapperDxe never installed it => its init_done
      // check failed. Read the PMIF registers DIRECTLY here (poll path, so this
      // stays pinned at the bottom of the console band and cannot scroll away)
      // to expose WHY: a dead PWRAP bus reads 0xffffffff everywhere, while a
      // live bus with a wrong completion bit shows a real STA value.
      //   base        = 0x10026000
      //   INIT_DONE   = base + 0x000
      //   SWINF_2_STA = base + 0xCA8   (init_done V3 == STA bit15)
      UINT32 InitDone = MmioRead32 (0x10026000 + 0x000);
      UINT32 Sta      = MmioRead32 (0x10026000 + 0xCA8);
      DEBUG ((DEBUG_ERROR,
        "PMICKEY: pmic protocol Not Found (%r). PMIF INIT_DONE=0x%08x "
        "STA=0x%08x (bit15=%d)\n",
        Status, InitDone, Sta, (Sta >> 15) & 1));
      mPmicBindLogged = TRUE;
    }
    return;
  }

  // Bound (possibly late). Register the POWER key now (PMIC path).
  // Volume Up/Down are KPD, not PMIC -- they are already registered in the
  // constructor as KEY_DEVICE_TYPE_KPD and don't need the PMIC protocol.
  StaticContext              = KeypadKeyCodeToKeyContext (116); // Power
  StaticContext->DeviceType  = KEY_DEVICE_TYPE_PMIC;
  StaticContext->Button      = 1;
  StaticContext->IsValid     = TRUE;

  DEBUG ((DEBUG_ERROR, "PMICKEY: pmic protocol bound, power key enabled\n"));
  mPmicBindLogged = TRUE;
}

EFI_STATUS KeypadDeviceImplGetKeys(
    KEYPAD_DEVICE_PROTOCOL *This, KEYPAD_RETURN_API *KeypadReturnApi,
    UINT64 Delta)
{
  BOOLEAN GpioStatus;
  BOOLEAN IsPressed = FALSE;
  UINTN Index;

  // Re-attempt PMIC binding on every poll until it succeeds (or logs once).
  TryBindPmicKeys ();

  for (Index = 0; Index < (sizeof(KeyList) / sizeof(KeyList[0])); Index++) {
    KEY_CONTEXT_PRIVATE *Context = KeyList[Index];

    // check if this is a valid key
    if (Context->IsValid == FALSE)
      continue;

    // get status
    if (Context->DeviceType == KEY_DEVICE_TYPE_KPD) {
      // SoC KPD matrix @0x10010000, KP_MEM1 @+0x04.
      // bit==0 => pressed (verified empirically on cannon).
      // Button field stores the bit index (0=VolUp, 1=VolDown).
      UINT16 Mem1 = MmioRead16 (0x10010000 + 0x04);
      IsPressed = ((Mem1 & (1u << Context->Button)) == 0);
    } else if (Context->DeviceType == KEY_DEVICE_TYPE_LEGACY) {
      MtkGpio->Get (Context->Gpio, &GpioStatus);
      if ((!GpioStatus && Context->ActiveLow) ||
          (GpioStatus   && !Context->ActiveLow)) {
        IsPressed = TRUE;
      }
    } else if (Context->DeviceType == KEY_DEVICE_TYPE_PMIC) {
      if (Context->Button == 0) {
        MtkPmic->HomeButtonDebounce (&IsPressed);
      } else if (Context->Button == 1) {
        MtkPmic->PowerButtonDebounce (&IsPressed);
      } else {
        continue;
      }
    } else {
      continue;
    }

    LibKeyUpdateKeyStatus(
        &Context->EfiKeyContext, KeypadReturnApi, IsPressed, Delta);
  }

  return EFI_SUCCESS;
}