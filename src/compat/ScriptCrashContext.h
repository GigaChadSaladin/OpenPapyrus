#pragma once

// DIVERGENCE (jjamppong compat v1.3): "which Papyrus script was running" for crash diagnosis
//
// Why: Crash Logger prints Papyrus stack lines only for objects whose RTTI is the GAME's `BSScript::Internal::CodeTasklet`
// (CrashLoggerSSE Introspection, keyed on ".?AVCodeTasklet@Internal@BSScript@@" inside the game module). Open Papyrus runs its own
// CodeTasklet from OpenPapyrus.dll and runs natives on its own worker / update threads, so those lines are gone in every crash log.
//
// What: every thread that runs Papyrus code records the Stack it is running in a thread_local (one store on entry, one on exit; see ScriptScope).
// A vectored exception handler, for fatal-class exception codes only, formats that thread's recorded stack (up to 8 frames,
// "[Script].Function() line N, self = FormID") into a preallocated buffer and writes it to "OpenPapyrus_LastScript.log" in the SKSE log folder.
//
// Crash Logger is never disturbed:
//   - The handler always returns EXCEPTION_CONTINUE_SEARCH and never changes the exception record, the context or any filter.
//   - It is registered LAST in the vectored list (AddVectoredExceptionHandler(0, ...)), so any other vectored handler that fixes an exception
//     (returns EXCEPTION_CONTINUE_EXECUTION) runs first and we do not even see it.
//   - No heap, no logger, no lock, no CRT formatting inside the handler: an atomic try-flag (skip, never wait), hand-rolled formatting, frame
//     reads inside __try/__except, and plain WriteFile on a handle opened at load.
//   - Stack overflow (C00000FD) is skipped on purpose: the handler would run on the last page of the stack and a second overflow there would kill
//     the process before Crash Logger writes its log.
//
// Why the file is written at FIRST chance (no "really crashing" signal is usable): Crash Logger 1.16.0 (pack version) installs a vectored
// handler that calls SetUnhandledExceptionFilter(its own filter) on EVERY exception, and that filter does TerminateProcess without calling a
// previous filter (CrashLoggerSSE v1.16.0 src/Crash/CrashHandler.cpp, VectoredExceptions/UnhandledExceptions). A chained
// SetUnhandledExceptionFilter of ours would be replaced before it could run, and TerminateProcess sends no DLL detach. So the file is
// overwritten at each fatal-class exception raised while a Papyrus stack is recorded on the faulting thread, with a note that it may be first
// chance. The last write before a crash is the crash: compare its exception address and time with the Crash Logger log.
//
// Test (debug only): configure with -DJJ_TEST_CRASH=ON (CMake option, OFF by default, never ship it ON). That registers two natives on the
// script "OpenPapyrusJJTest":
//     Scriptname OpenPapyrusJJTest Hidden
//     Function CrashOnTasklet(int aiMode) global native       ; callable from tasklets: runs on a tasklet worker
//     Function CrashOnUpdateThread(int aiMode) global native  ; not callable from tasklets: runs on the VM update thread
//   aiMode 0 = access violation caught inside the native (game keeps running: the file gets a record, Crash Logger stays silent)
//   aiMode 1 = real access violation (CTD: Crash Logger log + the file name the same exception address)
//   Compile that .psc, call it from a test script (or `cgf "OpenPapyrusJJTest.CrashOnTasklet" 0` in the console) and read
//   My Games/Skyrim Special Edition/SKSE/OpenPapyrus_LastScript.log

namespace RE::BSScript
{
	class Stack;
}

namespace compat::crashctx
{
	enum class ScopeKind : std::uint32_t
	{
		kNone = 0,
		kTasklet = 1,     // CodeTasklet::Process slice
		kNativeCall = 2,  // IFunction::Call made by the VM (tasklet worker hand-over, update thread, latent resume)
	};

	struct ThreadScript
	{
		RE::BSScript::Stack* stack{ nullptr };
		ScopeKind            kind{ ScopeKind::kNone };
	};

	// Per thread: the Papyrus stack this thread is running right now (nullptr = none). Read by the exception handler on the faulting thread
	inline constinit thread_local ThreadScript currentScript{};

	// Records a_stack as the running stack of this thread for the lifetime of the guard. Nests: restores the outer record on exit
	class ScriptScope final
	{
	public:
		ScriptScope(RE::BSScript::Stack* a_stack, ScopeKind a_kind) noexcept :
			outer(currentScript)
		{
			currentScript = ThreadScript{ a_stack, a_kind };
		}

		~ScriptScope() { currentScript = outer; }

		ScriptScope(const ScriptScope&) = delete;
		ScriptScope(ScriptScope&&) = delete;
		ScriptScope& operator=(const ScriptScope&) = delete;
		ScriptScope& operator=(ScriptScope&&) = delete;

	private:
		ThreadScript outer;
	};

	// Call once from SKSEPluginLoad after SKSE::Init. Opens the output file and registers the vectored handler. Never fails the plugin:
	// any setup error only disables this diagnostic (warning in OpenPapyrus.log)
	void Install();
}
