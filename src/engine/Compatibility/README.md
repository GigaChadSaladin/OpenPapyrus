## Summary
The engine implementation of `VirtualMachine` speeds up all native calls allowing back-to-back calls on functions that
would previously take an entire frame per call

Consequently, some native functions can mistime. While each native function will run the way they expect, scripts that call
specific pairing of functions, such as removing then adding an existing spell (often used to modify the spell effect), can result in incorrect expectations:

Vanilla: The old spell is removed in one frame. The next frame, the new version of that spell is added
OpenPapyrus: The old spell is removed in one frame, the add spell does not take effect. 

Cause: `RemoveSpell` is deferred, but `AddSpell` runs immediate. Even though a script would correctly call `RemoveSpell -> AddSpell`,
the *actual removal* is deferred, so:

- `RemoveSpell` queues into the task pool, returns to the script
- script calls `AddSpell`
- spell is added, then returns
- deferred `RemoveSpell` logic runs, removing the just added spell

The long-term fix is to attack the native functions directly; investigate why each pair/setup breaks when ran together in
one frame, and find a suitable fix for the function directly as hooks or re-implementations. 
Each fix can remove functions from the compatibility helper, which will restore the speed boost

## jjamppong compat fork (v1.3)

The helper above is upstream 1.1.0 (commit 4d21f90). The fork already had its own pacing before it: the Papyrus Tweaks NG 4.1.1
default exclusions (`VanillaPacing.h`, `GetCallPacing` in `VirtualMachine.cpp`). The two are layered like this:

1. A tasklet worker that would hand a native to the update window first asks `GetCallPacing`. If it says yes, the call is held
   for the next `Update` (`DeferFunctionCall`) and runs there from the message loop, as the stack's first paced call of that `Update`
   (`ClaimVanillaPacedCall`). This is unchanged from v1.2.
2. Only natives that `GetCallPacing` lets through reach the update window. `ServeUpdateRequests` then asks the helper
   (`IsBlockedForUpdateWindow`). A blocked call completes with `kFailedRetry`, the worker parks the stack (`kOther`) and the synchronous
   sweep of the next `Update` runs it on the update thread, where it is not asked again.
3. Every native run directly by a non-tasklet `AttemptFunctionCall` (the message loop, including the PT NG deferred calls, and the
   sweep retry) and every native served in step 2 is noted (`NoteFunctionCall`), exactly as upstream. Noted calls are never delayed
   themselves. The helper state is cleared at `MarkUpdateStart` and `MarkUpdateEnd`.

So a native is never delayed twice:
- The polling readers are in `GetCallPacing` (checked first, even for tasklet-callable natives, as in v1.2) and are deferred in
  step 1. They never reach step 2. The list lives only in `CompatibilityHelper.cpp` (`IsPollingFunction`).
- The 8 time-sensitive `Actor` natives match PT NG's `Add`, `Remove`, `Equip` or `Unequip` prefix, and `Debug.SendAnimationEvent`
  matches the `Debug` class (and the `Send` prefix). Unless a native is registered as callable from tasklets, step 1 already defers
  it, so the helper adds nothing to it. If it is tasklet-callable (PT NG rule 1 lets it through), step 2 is what keeps it a frame apart.
- `GetCallPacing` depends only on the function, so a call the helper delayed is not paced again by the update-thread
  `ClaimVanillaPacedCall` check when the sweep retries it.

Fork change to the helper itself: `sensitiveObjectsCalled` has a lock, because the fork notes calls from whichever thread runs a
non-tasklet `AttemptFunctionCall` (it can be the thread that completes a latent call).
