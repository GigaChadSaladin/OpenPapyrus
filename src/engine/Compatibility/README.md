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
