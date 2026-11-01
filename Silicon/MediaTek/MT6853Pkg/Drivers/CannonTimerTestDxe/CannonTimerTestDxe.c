/** @file
  Timer test for cannon bring-up.

  Draws straight into the framebuffer (no GOP, no console, no SimpleInit UI),
  clears the panel first and keeps a margin at the top so the text never ends
  up under the camera cutout.

  The driver halts the boot after the tests so the result stays readable. A
  live heartbeat line keeps updating afterwards: its counter can only advance
  from TimerDxe interrupt callbacks, so it doubles as proof that the timer
  really works.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/BaseLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/DebugLib.h>
#include <Resources/font5x12.h>
#include <Resources/FbColor.h>

#define LINE_GAP      6
#define TEST_PERIOD   1000000ULL   // 100 ms, in 100 ns units
#define TEST_WINDOW   2000000ULL   // 2 s of busy wait

STATIC volatile UINT32  *mFb;
STATIC UINT32           mStride;
STATIC UINT32           mHeight;
STATIC UINT32           mLiveY;

STATIC CONST UINT32     mLeftMargin = 24;
STATIC CONST UINT32     mTopMargin  = 180;
STATIC CONST UINT32     mScale      = 3;

STATIC UINT64           mFreq;

// Shared with the periodic test callback.
STATIC volatile UINTN   mTicks;
STATIC volatile UINT64  mFirstPct;
STATIC volatile UINT64  mLastPct;
STATIC volatile UINT64  mMaxDelta;

// Shared with the live heartbeat callback.
STATIC UINT64           mStartPct;
STATIC volatile UINTN   mLiveTicks;

STATIC
UINT64
ReadCntpct (
  VOID
  )
{
  UINT64 Value;

  __asm__ volatile ("isb; mrs %0, CNTPCT_EL0" : "=r" (Value));
  return Value;
}

STATIC
UINT64
ReadCntfrq (
  VOID
  )
{
  UINT64 Value;

  __asm__ volatile ("isb; mrs %0, CNTFRQ_EL0" : "=r" (Value));
  return Value;
}

STATIC
VOID
BusyWait (
  IN UINT64 MicroSeconds
  )
{
  UINT64 End;

  // Reads CNTPCT directly instead of using gBS->Stall(): Stall raises the TPL
  // to HIGH, which would delay timer event dispatch and invalidate the test.
  End = ReadCntpct () + (MicroSeconds * mFreq) / 1000000ULL;
  while (ReadCntpct () < End) {
  }
}

STATIC
VOID
FbFill (
  IN UINT32 Color
  )
{
  UINTN Count;
  UINTN Index;

  Count = (UINTN)mStride * mHeight;
  for (Index = 0; Index < Count; Index++) {
    mFb[Index] = Color;
  }
}

STATIC
VOID
FbRect (
  IN UINT32 X,
  IN UINT32 Y,
  IN UINT32 Width,
  IN UINT32 Height,
  IN UINT32 Color
  )
{
  UINT32 Row;
  UINT32 Col;

  for (Row = 0; Row < Height; Row++) {
    for (Col = 0; Col < Width; Col++) {
      mFb[(UINTN)(Y + Row) * mStride + X + Col] = Color;
    }
  }
}

STATIC
VOID
FbChar (
  IN UINT32 X,
  IN UINT32 Y,
  IN UINT32 Fg,
  IN UINT32 Bg,
  IN CHAR8  Ch
  )
{
  UINT32 *Glyph;
  UINT32  Half;
  UINT32  Row;
  UINT32  Col;
  UINT32  Sx;
  UINT32  Sy;
  UINT32  Bits;

  if ((Ch < 32) || (Ch > 126)) {
    Ch = '?';
  }

  Glyph = &font5x12[(Ch - 32) * 2];
  for (Half = 0; Half < 2; Half++) {
    for (Row = 0; Row < 6; Row++) {
      Bits = (Glyph[Half] >> (Row * FONT_WIDTH)) & 0x1F;
      for (Sy = 0; Sy < mScale; Sy++) {
        UINT32 Py = Y + (Half * 6 + Row) * mScale + Sy;
        for (Col = 0; Col < FONT_WIDTH; Col++) {
          UINT32 Color = (((Bits >> Col) & 1) != 0) ? Fg : Bg;
          for (Sx = 0; Sx < mScale; Sx++) {
            mFb[(UINTN)Py * mStride + X + Col * mScale + Sx] = Color;
          }
        }
      }
    }
  }
}

STATIC
UINT32
FbText (
  IN UINT32      X,
  IN UINT32      Y,
  IN UINT32      Fg,
  IN UINT32      Bg,
  IN CONST CHAR8 *Str
  )
{
  UINT32 Cx;

  Cx = X;
  while (*Str != '\0') {
    if (*Str == '\n') {
      Cx = X;
      Y += FONT_HEIGHT * mScale + LINE_GAP;
    } else {
      FbChar (Cx, Y, Fg, Bg, *Str);
      Cx += (FONT_WIDTH + 1) * mScale;
    }

    Str++;
  }

  return Y + FONT_HEIGHT * mScale + LINE_GAP;
}

STATIC
VOID
EFIAPI
PeriodicNotify (
  IN EFI_EVENT Event,
  IN VOID      *Context
  )
{
  UINT64 Now;

  Now = ReadCntpct ();
  if (mTicks == 0) {
    mFirstPct = Now;
  } else {
    UINT64 Delta = Now - mLastPct;
    if (Delta > mMaxDelta) {
      mMaxDelta = Delta;
    }
  }

  mLastPct = Now;
  mTicks++;
}

STATIC
VOID
EFIAPI
LiveNotify (
  IN EFI_EVENT Event,
  IN VOID      *Context
  )
{
  CHAR8  Line[96];
  UINT64 Now;
  UINT64 Us;

  mLiveTicks++;
  Now = ReadCntpct ();
  Us  = ((Now - mStartPct) * 1000000ULL) / mFreq;

  AsciiSPrint (
    Line,
    sizeof (Line),
    "LIVE  %lu.%03lu s   heartbeats=%lu  ",
    Us / 1000000ULL,
    (Us / 1000ULL) % 1000ULL,
    (UINT64)mLiveTicks
    );

  FbRect (mLeftMargin, mLiveY, 900, FONT_HEIGHT * mScale, FB_BGRA8888_BLACK);
  FbText (mLeftMargin, mLiveY, FB_BGRA8888_GREEN, FB_BGRA8888_BLACK, Line);
}

EFI_STATUS
EFIAPI
CannonTimerTestEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_EVENT   Event;
  EFI_EVENT   LiveEvent;
  CHAR8       Line[128];
  UINT32      Y;
  UINTN       Ticks;
  UINT64      Start;
  UINT64      End;
  UINT64      AvgUs;
  UINT64      JitterUs;
  BOOLEAN     OneShotOk;
  BOOLEAN     PeriodicOk;
  BOOLEAN     TimerOk;

  mFb     = (volatile UINT32 *)(UINTN)FixedPcdGet32 (PcdMipiFrameBufferAddress);
  mStride = FixedPcdGet32 (PcdMipiFrameBufferWidth);
  mHeight = FixedPcdGet32 (PcdMipiFrameBufferHeight);
  mFreq   = ReadCntfrq ();

  // Start from a known screen: clear the whole panel before drawing anything.
  FbFill (FB_BGRA8888_BLACK);

  Y = mTopMargin;
  Y = FbText (mLeftMargin, Y, FB_BGRA8888_YELLOW, FB_BGRA8888_BLACK, "CANNON TIMER TEST\n");
  Y = FbText (mLeftMargin, Y, FB_BGRA8888_WHITE, FB_BGRA8888_BLACK, "raw framebuffer output, GUI disabled\n");

  AsciiSPrint (Line, sizeof (Line), "CNTFRQ_EL0 = %lu Hz\n", mFreq);
  Y = FbText (mLeftMargin, Y, FB_BGRA8888_SILVER, FB_BGRA8888_BLACK, Line);
  AsciiSPrint (Line, sizeof (Line), "CNTPCT_EL0 = %lu\n", ReadCntpct ());
  Y = FbText (mLeftMargin, Y, FB_BGRA8888_SILVER, FB_BGRA8888_BLACK, Line);
  Y += 12;

  //
  // TEST 1: periodic 100 ms timer event, observed for 2 s of CNTPCT time.
  //
  mTicks    = 0;
  mFirstPct = 0;
  mLastPct  = 0;
  mMaxDelta = 0;
  Ticks     = 0;
  Start     = 0;
  End       = 0;
  Status = gBS->CreateEvent (
                  EVT_TIMER | EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  PeriodicNotify,
                  NULL,
                  &Event
                  );
  if (EFI_ERROR (Status)) {
    AsciiSPrint (Line, sizeof (Line), "TEST1 create event failed: %r\n", Status);
    Y = FbText (mLeftMargin, Y, FB_BGRA8888_RED, FB_BGRA8888_BLACK, Line);
  } else {
    gBS->SetTimer (Event, TimerPeriodic, TEST_PERIOD);
    Start = ReadCntpct ();
    BusyWait (TEST_WINDOW);
    End = ReadCntpct ();
    gBS->SetTimer (Event, TimerCancel, 0);
    gBS->CloseEvent (Event);
    Ticks = mTicks;
  }

  Y = FbText (mLeftMargin, Y, FB_BGRA8888_WHITE, FB_BGRA8888_BLACK, "TEST1  periodic 100 ms for 2 s\n");
  AsciiSPrint (Line, sizeof (Line), "   callbacks = %lu   (expect ~20)\n", (UINT64)Ticks);
  Y = FbText (mLeftMargin, Y, FB_BGRA8888_SILVER, FB_BGRA8888_BLACK, Line);
  AsciiSPrint (Line, sizeof (Line), "   elapsed   = %lu us\n", ((End - Start) * 1000000ULL) / mFreq);
  Y = FbText (mLeftMargin, Y, FB_BGRA8888_SILVER, FB_BGRA8888_BLACK, Line);

  AvgUs    = 0;
  JitterUs = 0;
  if (Ticks > 1) {
    AvgUs    = ((mLastPct - mFirstPct) * 1000000ULL) / (mFreq * (Ticks - 1));
    JitterUs = (mMaxDelta * 1000000ULL) / mFreq;
  }

  AsciiSPrint (Line, sizeof (Line), "   avg period = %lu us   max jitter = %lu us\n", AvgUs, JitterUs);
  Y = FbText (mLeftMargin, Y, FB_BGRA8888_SILVER, FB_BGRA8888_BLACK, Line);
  PeriodicOk = (Ticks >= 17) && (Ticks <= 23);
  Y = FbText (
        mLeftMargin,
        Y,
        PeriodicOk ? FB_BGRA8888_GREEN : FB_BGRA8888_RED,
        FB_BGRA8888_BLACK,
        PeriodicOk ? "   PERIODIC OK\n" : "   PERIODIC FAILED\n"
        );
  Y += 12;

  //
  // TEST 2: one-shot 500 ms timer, polled after 700 ms.
  //
  OneShotOk = FALSE;
  Status    = gBS->CreateEvent (EVT_TIMER, TPL_CALLBACK, NULL, NULL, &Event);
  if (!EFI_ERROR (Status)) {
    gBS->SetTimer (Event, TimerRelative, 5000000ULL);
    BusyWait (700000ULL);
    OneShotOk = (BOOLEAN)(gBS->CheckEvent (Event) == EFI_SUCCESS);
    gBS->CloseEvent (Event);
  }

  Y = FbText (mLeftMargin, Y, FB_BGRA8888_WHITE, FB_BGRA8888_BLACK, "TEST2  one-shot 500 ms, polled at 700 ms\n");
  Y = FbText (
        mLeftMargin,
        Y,
        OneShotOk ? FB_BGRA8888_GREEN : FB_BGRA8888_RED,
        FB_BGRA8888_BLACK,
        OneShotOk ? "   signalled at deadline: OK\n" : "   event never signalled: FAILED\n"
        );
  Y += 12;

  TimerOk = PeriodicOk && OneShotOk;
  Y = FbText (
        mLeftMargin,
        Y,
        TimerOk ? FB_BGRA8888_GREEN : FB_BGRA8888_RED,
        FB_BGRA8888_BLACK,
        TimerOk ? "RESULT: TIMER WORKS\n" : "RESULT: TIMER BROKEN\n"
        );
  Y += 6;
  Y = FbText (
        mLeftMargin,
        Y,
        FB_BGRA8888_SILVER,
        FB_BGRA8888_BLACK,
        "boot halted here; the heartbeat below only moves with timer IRQs\n"
        );

  //
  // Keep the screen alive: the heartbeat is driven purely by timer callbacks.
  //
  mLiveY    = Y + 18;
  mStartPct = ReadCntpct ();
  Status    = gBS->CreateEvent (
                     EVT_TIMER | EVT_NOTIFY_SIGNAL,
                     TPL_CALLBACK,
                     LiveNotify,
                     NULL,
                     &LiveEvent
                     );
  if (!EFI_ERROR (Status)) {
    gBS->SetTimer (LiveEvent, TimerPeriodic, 2500000ULL);
  }

  CpuDeadLoop ();
  return EFI_SUCCESS;
}
