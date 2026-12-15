#pragma once

// jjamppong compat v1 (private fork, case 190 patch B)
//
// Game-side fixes ported from Papyrus Tweaks NG 4.1.1 (Nightfallstorm, GPL-3.0, tag 4.1.1 = 7e1379b) so that they keep working
// once Papyrus Tweaks NG is disabled in favour of Open Papyrus. Every hook here patches GAME code that Open Papyrus does not replace
// (native registration, SkyrimVM save/dump/overstress code, CompiledScriptLoader construction, ObjectBindPolicy logging).
// Hooks that target the vanilla VM internals (AttemptFunctionCall, VMProcess, Linker, vanilla VM vtable) are NOT ported: Open Papyrus
// replaces that code, so they would be dead.
//
// Settings are hard-coded to the values of the modpack's PapyrusTweaks.ini (= PT NG 4.1.1 defaults for these keys):
//   [Fixes]      bFixToggleScriptsCommand = true, bFixIsHostileToActorCrash = true
//   [VM Tweaks]  iStackDumpTimeoutMS = 15000, bEnableDocStrings = true, bEnableDebugInformation = true
//   [Logging]    bImproveBaseTypeMismatchLogs = true
//
// Source map (PT NG 4.1.1):
//   FixIsHostileToActorCrash   src/ModifyHooks.h:254-291
//   FixToggleScriptsSave/Dump  src/ModifyHooks.h:148-218
//   StackDumpTimeoutHook       src/ModifyHooks.h:103-146
//   EnableLoadDocStrings/Debug src/ModifyHooks.h:350-390
//   BaseTypeMismatch           src/LoggerHooks.h:123-168

namespace compat::ptng
{
	namespace settings
	{
		inline constexpr bool         kFixToggleScriptsCommand = true;
		inline constexpr bool         kFixIsHostileToActorCrash = true;
		inline constexpr std::int32_t kStackDumpTimeoutMS = 15000;  // <0: leave vanilla 5000, 0: disable stack dumps, >0: new threshold
		inline constexpr bool         kEnableDocStrings = true;
		inline constexpr bool         kEnableDebugInformation = true;
		inline constexpr bool         kImproveBaseTypeMismatchLogs = true;
	}

	// Trampoline bytes the fixes below can take at most (each write_call<5>/write_branch<5> allocates one 14-byte absolute jump; the
	// stack dump timeout is an in-place 5-byte write and takes none):
	//   IsHostileToActor 14 + ToggleScripts save 14 + ToggleScripts dump 14 + CompiledScriptLoader (doc strings + debug info, one thunk) 14
	//   + BaseTypeMismatch 14 = 70
	inline constexpr std::size_t kTrampolineBytes = 5 * 14;

	// Call from SKSEPluginLoad after SKSE::Init (the trampoline must exist). Never fails the plugin: a site whose bytes do not look like
	// the expected instruction is skipped with a warning in OpenPapyrus.log
	void Install();

	// Call on SKSE kPostLoad: warns when PapyrusTweaks.dll is loaded as well (it would patch the same game sites a second time), and logs
	// PapyrusCatchUp.ini [VMCatchUp] Mode when PapyrusCatchUp.dll is loaded (warning unless off: extra Update passes per frame)
	void OnPostLoad();
}
