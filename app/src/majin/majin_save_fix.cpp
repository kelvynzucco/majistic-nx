// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Save-game GetOverlappedResult LastError fix (PAL 0.0.0.3).
//
// Root cause:
//   Majin's save-game state machine (sub_821B9A00, PAL 0.0.0.3) opens save0X.dat
//   with FILE_FLAG_OVERLAPPED and calls WriteFile (sub_8267B6C8). ReXGlue's
//   NtWriteFile writes all 40,928 bytes synchronously (setting overlapped->Internal = 0,
//   InternalHigh = 40928) and then returns STATUS_PENDING because the file is async,
//   so XDK WriteFile returns FALSE with thread LastError = ERROR_IO_PENDING (997).
//
//   sub_821B9A00 immediately advances to state 4 (loc_821B9E48) and polls
//   GetOverlappedResult (sub_8267B510, bWait = FALSE). Because the write already
//   completed, GetOverlappedResult returns TRUE (1) with 40,928 bytes WITHOUT
//   modifying thread LastError, leaving LastError == 997.
//
//   sub_821B9A00 then calls GetLastError() unconditionally and dispatches on 997
//   to loc_821BA008, which has a bug in the original Xbox 360 binary (unlike the
//   matching load/create functions sub_821BA210 / sub_821BAD00 and unlike the 0 and
//   996 branches in sub_821B9A00 itself): after closing the handle and container it
//   stores 4 (failure) into r31+516 and 1 (write error) into r31+84 instead of 2
//   (success). On real hardware this branch was never hit because the HDD write was
//   still pending on the first poll, causing GetOverlappedResult to set LastError to
//   ERROR_IO_INCOMPLETE (996) and routing completion through the 996 success branch.
//
// Fix:
//   When XDK GetOverlappedResult (sub_8267B510) returns TRUE (1) -- meaning the
//   overlapped operation completed with NTSTATUS >= 0 -- clear thread LastError
//   to ERROR_SUCCESS (0) if it was left at ERROR_IO_PENDING (997) or
//   ERROR_IO_INCOMPLETE (996). That routes sub_821B9A00 (as well as sub_821BA210,
//   sub_821BAD00, and sub_821B9278) cleanly into their explicit GetLastError() == 0
//   success paths (r31+516 = 2, r31+84 untouched), while leaving all non-save callers
//   (which only inspect GetLastError when GetOverlappedResult returns FALSE) unaffected.

#include "../generated/renut_pch.h"

#include <cstdint>

REX_EXTERN(__imp__sub_8267B510);  // XDK GetOverlappedResult (PAL 0.0.0.3)
REX_EXTERN(__imp__sub_8267D418);  // XDK GetLastError        (PAL 0.0.0.3)
REX_EXTERN(__imp__sub_8267D3C8);  // XDK SetLastError        (PAL 0.0.0.3)

REX_EXTERN(sub_8267B510) {
  __imp__sub_8267B510(ctx, base);
  if (ctx.r3.u32 != 0) {
    PPCContext err_ctx = ctx;
    __imp__sub_8267D418(err_ctx, base);
    if (err_ctx.r3.u32 == 997u || err_ctx.r3.u32 == 996u) {
      err_ctx.r3.u64 = 0;
      __imp__sub_8267D3C8(err_ctx, base);
    }
  }
}
