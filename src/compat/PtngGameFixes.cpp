#include "compat/PtngGameFixes.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

// jjamppong compat v1 - see PtngGameFixes.h. Ported from Papyrus Tweaks NG 4.1.1 (GPL-3.0). Every deviation from PT NG is marked `DIVERGENCE (compat):`

namespace compat::ptng
{
	namespace
	{
		using VM = RE::BSScript::Internal::VirtualMachine;

		constexpr std::uint8_t kCallRel32 = 0xE8;
		constexpr std::uint8_t kJmpRel32 = 0xE9;

		using Bytes5 = std::array<std::uint8_t, 5>;

		[[nodiscard]] bool IsRuntime1_6_1170()
		{
			return REL::Module::IsAE() && REL::Module::get().version() == REL::Version(1, 6, 1170, 0);
		}

		// DIVERGENCE (compat): PT NG writes without looking at the site. Here the opcode must match (any runtime) or the fix is skipped with a
		// warning instead of patching unknown code. On 1.6.1170 the full vanilla bytes are known (checked offline against the unpacked exe by
		// work/c190/parts/B-tools/ptng_bytecheck.py); a different rel32 there means another plugin already redirected the instruction. A CALL
		// thunk then chains on top of it exactly like it would on top of the original; the save hook's JMP is replaced (its thunk never calls
		// `func`), the same as PT NG does
		[[nodiscard]] bool VerifySite(std::string_view a_name, const REL::Relocation<std::uintptr_t>& a_target, std::uint8_t a_opcode, const Bytes5& a_vanilla1170)
		{
			const bool chains = a_opcode == kCallRel32;
			const auto bytes = reinterpret_cast<const std::uint8_t*>(a_target.address());
			if (bytes[0] != a_opcode) {
				logger::warn("[compat] {} NOT installed: expected opcode {:02X} at offset {:X} but found {:02X} (unsupported game version, or another plugin changed this spot)",
					a_name, a_opcode, a_target.offset(), bytes[0]);
				return false;
			}
			if (IsRuntime1_6_1170() && std::memcmp(bytes, a_vanilla1170.data(), a_vanilla1170.size()) != 0) {
				logger::info("[compat] {}: the instruction at offset {:X} was already redirected by another plugin, {}", a_name, a_target.offset(),
					chains ? "chaining on top of it" : "overwriting that redirect (JMP site, not chained)");
			}
			return true;
		}

		// ---------------------------------------------------------------------------------------------------------------------------------
		// [Fixes] bFixIsHostileToActorCrash (PT NG 4.1.1 ModifyHooks.h:254-291)
		// Actor.IsHostileToActor(Actor akActor) crashes when akActor is NONE. The registration of that native (game code, Actor native
		// registration function 54784) hands the callback to the NativeFunction constructor; the hook swaps it for a wrapper that logs and
		// returns false for NONE.
		// Open Papyrus: binds the game's NativeFunction object unchanged (BindNativeMethod) and calls it with its own VM pointer
		// (engine/BSScript/Internal/VirtualMachine.cpp:2504 and :3385, `reinterpret_cast<RE::BSScript::Internal::VirtualMachine*>(this)`).
		// A NONE object argument reaches the native as a typed NONE Variable (ValidateSignatureAndFixupNones, VirtualMachine.cpp:110-111),
		// which the game's argument unpacking turns into a null Actor* - the same as in vanilla, so the NONE check below still catches it.
		// ---------------------------------------------------------------------------------------------------------------------------------
		struct FixIsHostileToActorCrash
		{
			using Callback = bool(VM* a_vm, RE::VMStackID a_stackID, RE::Actor* a_self, RE::Actor* a_other);

			static inline Callback* original{ nullptr };  // Original IsHostileToActor

			static bool IsHostileToActorEx(VM* a_vm, RE::VMStackID a_stackID, RE::Actor* a_self, RE::Actor* a_other)
			{
				if (!a_other) {
					// TraceStack is IVirtualMachine vfunc 02 in CLIB (RE/I/IVirtualMachine.h) and in Open Papyrus' own interface
					// (engine/BSScript/IVirtualMachine.h:32), so through the IVirtualMachine base this reaches Open Papyrus' TraceStack
					// (VirtualMachine.cpp:465), which finds the stack by id and posts the error like the vanilla VM does
					static_cast<RE::BSScript::IVirtualMachine*>(a_vm)->TraceStack(
						"Actor argument is NONE for Actor.IsHostileToActor()! Mod authors: This normally crashes the game in vanilla, but is fixed by Papyrus Tweaks NG",  // PT NG 4.1.1 text, unchanged
						a_stackID,
						RE::BSScript::ErrorLogger::Severity::kError);
					return false;
				}
				return original(a_vm, a_stackID, a_self, a_other);
			}

			// Easiest hook here is to replace the original IsHostileToActor callback with our own
			static std::uint64_t thunk(std::uint64_t a_unk, char* a_functionName, char* a_className, std::uintptr_t a_callback, VM** a_vm)
			{
				// DIVERGENCE (compat): never store our own wrapper as the "original" (would recurse forever if the constructor were reached twice)
				if (a_callback != reinterpret_cast<std::uintptr_t>(&IsHostileToActorEx)) {
					original = reinterpret_cast<Callback*>(a_callback);  // Store the original so we can invoke it later
				}
				return func(a_unk, a_functionName, a_className, reinterpret_cast<std::uintptr_t>(&IsHostileToActorEx), a_vm);
			}

			static inline REL::Relocation<decltype(thunk)> func;

			static void Install()
			{
				const REL::Relocation<std::uintptr_t> target{ REL::RelocationID(53960, 54784), REL::VariantOffset(0x2CA6, 0x2FDB, 0x2BA4) };
				if (!VerifySite("FixIsHostileToActorCrash", target, kCallRel32, { 0xE8, 0x90, 0x4E, 0x00, 0x00 })) {
					return;
				}
				util::write_thunk_call<FixIsHostileToActorCrash>(target.address());

				logger::info("[compat] FixIsHostileToActorCrash hooked at offset {:x}", target.offset());
			}
		};

		// ---------------------------------------------------------------------------------------------------------------------------------
		// [Fixes] bFixToggleScriptsCommand (PT NG 4.1.1 ModifyHooks.h:148-218, field access as in PT NG 4.2.1 fix/ToggleScript.cpp)
		// Saving (54016) and stack dumping (54020) end with SkyrimVM::SetFrozen(this, false) (53956: lock +0x678, byte store +0x680, unlock),
		// which silently re-enables scripts the player turned off with the ToggleScripts console command. Only unfreeze when script
		// processing is enabled. This is SkyrimVM code; Open Papyrus reads the frozen state back through the game's IFreezeQuery.
		// ---------------------------------------------------------------------------------------------------------------------------------
		void UnfreezeScripts(RE::SkyrimVM* a_this, bool a_frozen)
		{
			if (RE::Script::GetProcessScripts()) {  // Only unfreeze script processing if script processing is enabled
				auto& data = a_this->GetVMRuntimeData();
				data.frozenLock.Lock();
				data.isFrozen = a_frozen;
				data.frozenLock.Unlock();
			}
		}

		struct FixToggleScriptsSaveHook
		{
			static void thunk(RE::SkyrimVM* a_this, bool a_frozen)
			{
				UnfreezeScripts(a_this, a_frozen);
			}

			static inline REL::Relocation<decltype(thunk)> func;

			static void Install()
			{
				const REL::Relocation<std::uintptr_t> target{ REL::RelocationID(53205, 54016), REL::VariantOffset(0x46, 0x46, 0x41) };

				if (REL::Module::IsVR()) {
					if (!VerifySite("FixToggleScriptsSaveHook", target, kCallRel32, { 0xE9, 0xB5, 0x96, 0xFF, 0xFF })) {
						return;
					}
					util::write_thunk_call<FixToggleScriptsSaveHook>(target.address());
				} else {
					if (!VerifySite("FixToggleScriptsSaveHook", target, kJmpRel32, { 0xE9, 0xB5, 0x96, 0xFF, 0xFF })) {
						return;
					}
					// Save code uses jmp over call, and expects `SkyrimVM->SetFrozen()` to return from the save function, so we can't use a
					// regular thunk call.
					// DIVERGENCE (compat): PT NG puts an Xbyak `jmp [rip+0]; dq thunk` stub in the trampoline and branches to that stub; branching
					// straight to the thunk is the same control flow (write_branch<5> already goes through a 14-byte absolute jump) without Xbyak
					SKSE::GetTrampoline().write_branch<5>(target.address(), thunk);
				}

				logger::info("[compat] FixToggleScriptsSaveHook for saves hooked at offset {:x}", target.offset());
			}
		};

		struct FixToggleScriptsDumpHook
		{
			static void thunk(RE::SkyrimVM* a_this, bool a_frozen)
			{
				UnfreezeScripts(a_this, a_frozen);
			}

			static inline REL::Relocation<decltype(thunk)> func;

			static void Install()
			{
				const REL::Relocation<std::uintptr_t> target{ REL::RelocationID(53209, 54020), REL::VariantOffset(0xCC, 0xCC, 0xCC) };
				if (!VerifySite("FixToggleScriptsDumpHook", target, kCallRel32, { 0xE8, 0x0F, 0x94, 0xFF, 0xFF })) {
					return;
				}
				util::write_thunk_call<FixToggleScriptsDumpHook>(target.address());

				logger::info("[compat] FixToggleScriptsDumpHook for stack dumps hooked at offset {:x}", target.offset());
			}
		};

		// ---------------------------------------------------------------------------------------------------------------------------------
		// [VM Tweaks] iStackDumpTimeoutMS (PT NG 4.1.1 ModifyHooks.h:103-146)
		// SkyrimVM's overstress check (54006) dumps all stacks once Papyrus has been overstressed for `add eax, 5000` ms. Replace the
		// immediate. Open Papyrus only reports its suspended stack count to this vanilla check, the decision itself is still made here.
		// ---------------------------------------------------------------------------------------------------------------------------------
		struct StackDumpTimeoutHook
		{
			// Same bytes Xbyak's `add(eax, timeoutMS)` emits (PT NG fills 5 NOPs first, then writes the shorter form if it fits in imm8)
			[[nodiscard]] static Bytes5 Encode(std::int32_t a_timeoutMS)
			{
				if (a_timeoutMS >= -128 && a_timeoutMS <= 127) {
					return { 0x83, 0xC0, static_cast<std::uint8_t>(a_timeoutMS), 0x90, 0x90 };  // add eax, imm8 ; nop ; nop
				}
				const auto imm = static_cast<std::uint32_t>(a_timeoutMS);
				return { 0x05,  // add eax, imm32
					static_cast<std::uint8_t>(imm & 0xFF), static_cast<std::uint8_t>((imm >> 8) & 0xFF),
					static_cast<std::uint8_t>((imm >> 16) & 0xFF), static_cast<std::uint8_t>((imm >> 24) & 0xFF) };
			}

			static void Install()
			{
				// DIVERGENCE (compat): clamp like PT NG 4.2.1 tweak/StackDump.h (4.1.1 had no clamp; 15000 is far below it anyway)
				constexpr auto timeoutMS = std::min(settings::kStackDumpTimeoutMS, 50000000);
				static_assert(timeoutMS > 0, "PT NG 4.1.1 only installs this tweak for values > 0 (ModifyHooks.h:408)");

				const REL::Relocation<std::uintptr_t> target{ REL::RelocationID(53195, 54006), REL::VariantOffset(0x6E, 0x71, 0x6E) };
				constexpr Bytes5 vanilla{ 0x05, 0x88, 0x13, 0x00, 0x00 };  // add eax, 5000 (immediate, so the same bytes on every runtime)
				const auto       patch = Encode(timeoutMS);

				// DIVERGENCE (compat): PT NG writes unconditionally; the verifying safe_write only writes when the vanilla `add eax, 5000` is there
				if (!REL::safe_write(target.address(), patch.data(), patch.size(), vanilla.data(), vanilla.size())) {
					logger::warn("[compat] StackDumpTimeout NOT installed: offset {:x} does not hold `add eax, 5000` (unsupported game version, or another plugin changed it)", target.offset());
					return;
				}

				logger::info("[compat] StackDumpTimeoutModifier ({} ms) hooked at offset {:x}", timeoutMS, target.offset());
			}
		};

		// ---------------------------------------------------------------------------------------------------------------------------------
		// [VM Tweaks] bEnableDocStrings + bEnableDebugInformation (PT NG 4.1.1 ModifyHooks.h:350-390)
		// SkyrimVM's constructor (53919) builds the game's CompiledScriptLoader at +0x664 with
		//   a_loadDebugInformation = INI [Papyrus] bLoadDebugInformation (this pack: 0) and a_loadDocStrings = false (xor r9d, r9d).
		// PT forces both to true, overriding Skyrim.ini. Open Papyrus keeps using this game loader (it only replaces the VM creation at
		// 53919+0xB6D, a different CALL), and its linker reads the per-script flag the loader fills (LinkerProcessor.cpp:49,
		// UnlinkedTypes::Object::loadDebugInformation) for line numbers in stack traces; doc strings are copied into its functions
		// (ScriptFunction.cpp:10, NativeFunctionStub.cpp:15).
		// ---------------------------------------------------------------------------------------------------------------------------------
		struct EnableLoadDebugInformationAndDocStrings
		{
			// DIVERGENCE (compat): PT NG installs two thunks (EnableLoadDocStrings, then EnableLoadDebugInformation) on the same CALL, each
			// forcing one flag and chaining into the other. One thunk forcing both is the same call with the same arguments, and takes one
			// trampoline jump instead of two
			static RE::BSScript::CompiledScriptLoader* thunk(RE::BSScript::CompiledScriptLoader* a_unmadeSelf, RE::SkyrimScript::Logger* a_logger, bool a_loadDebugInformation, bool a_loadDocStrings)
			{
				return func(
					a_unmadeSelf,
					a_logger,
					settings::kEnableDebugInformation ? true : a_loadDebugInformation,
					settings::kEnableDocStrings ? true : a_loadDocStrings);
			}

			static inline REL::Relocation<decltype(thunk)> func;

			static void Install()
			{
				// DIVERGENCE (compat): PT NG 4.2.x disables these hooks on AE 1.7.104+ (tweak/DebugMode.h); 4.1.1 predates that runtime
				if (REL::Module::IsAtLeast({ 1, 7, 104, 0 })) {
					logger::info("[compat] EnableLoadDebugInformation/DocStrings skipped on AE 1.7.104+ (as Papyrus Tweaks NG 4.2.x)");
					return;
				}

				const REL::Relocation<std::uintptr_t> target{ REL::RelocationID(53108, 53919), REL::VariantOffset(0x604, 0x664, 0x604) };
				if (!VerifySite("EnableLoadDebugInformation/DocStrings", target, kCallRel32, { 0xE8, 0xA7, 0x9B, 0xA7, 0x00 })) {
					return;
				}
				util::write_thunk_call<EnableLoadDebugInformationAndDocStrings>(target.address());

				logger::info("[compat] EnableLoadDebugInformation ({}) + EnableLoadDocStrings ({}) hooked at offset {:x}",
					settings::kEnableDebugInformation, settings::kEnableDocStrings, target.offset());
			}
		};

		// ---------------------------------------------------------------------------------------------------------------------------------
		// [Logging Tweaks] bImproveBaseTypeMismatchLogs (PT NG 4.1.1 LoggerHooks.h:123-168)
		// "Unable to bind script %s to %s because their base types do not match" is formatted in game code (53574+0x52C, formatter 12920,
		// 512-byte buffer). Show the script's inheritance chain, or say that the script does not exist / is not loaded.
		// The VM queries go through the game's VM pointer (SkyrimVM::impl), which is Open Papyrus' VM; TypeIsValid (vfunc 0x10) and
		// GetScriptObjectType1 (vfunc 0x09) have the same slots in CLIB and Open Papyrus' IVirtualMachine.h:39/46 and are implemented at
		// VirtualMachine.cpp:641 / :734.
		// ---------------------------------------------------------------------------------------------------------------------------------
		struct BaseTypeMismatch
		{
			// expands script name to include inheritance
			static std::string PrintScriptInfoInheritance(RE::BSScript::ObjectTypeInfo* a_scriptInfo)
			{
				// example: CustomQuest (CustomQuest->Quest->Form)
				std::string newScriptName = std::string(a_scriptInfo->name.c_str()) + " (" + std::string(a_scriptInfo->name.c_str()) + "->";
				while ((a_scriptInfo = a_scriptInfo->GetParent()) != nullptr) {
					newScriptName = newScriptName + a_scriptInfo->name.c_str() + "->";
				}
				return newScriptName.substr(0, newScriptName.size() - 2) + ")";
			}

			// DIVERGENCE (compat, review fix): the formatter is a sprintf_s-style function (12920 imports __stdio_common_vsprintf_s) writing into the
			// caller's 0x200-byte buffer; a result that does not fit ends the game through the invalid-parameter handler (fast fail, no crash log).
			// PT NG passes its longer texts unchecked; here a text that would not fit falls back to the vanilla arguments
			[[nodiscard]] static bool Fits(std::size_t a_bufferCount, const char* a_format, const char* a_scriptName, const char* a_objectName)
			{
				const int needed = std::snprintf(nullptr, 0, a_format, a_scriptName, a_objectName);
				return needed >= 0 && static_cast<std::size_t>(needed) < a_bufferCount;
			}

			// DIVERGENCE (compat): PT NG declares the formatter as returning bool; it returns int. The caller ignores the value
			// (next instruction `mov rcx,[r15+8]`, ptng_bytecheck.py), so returning the full int is the faithful pass-through
			static std::int32_t thunk(char* a_buffer, std::size_t a_bufferCount, const char* a_format, const char* a_scriptName, const char* a_objectName)
			{
				if (a_scriptName == nullptr || a_objectName == nullptr || a_format == nullptr || a_buffer == nullptr) {
					return func(a_buffer, a_bufferCount, a_format, a_scriptName, a_objectName);
				}

				// DIVERGENCE (compat): PT NG uses Internal::VirtualMachine::GetSingleton() (a cast of the same SkyrimVM::impl pointer to the
				// vanilla VM class). Use the IVirtualMachine interface itself, the only part Open Papyrus' VM shares with the vanilla class,
				// and fall back to the vanilla message if there is no VM yet
				const auto skyrimVM = RE::SkyrimVM::GetSingleton();
				const auto vm = skyrimVM ? skyrimVM->GetVMRuntimeData().impl.get() : nullptr;
				if (!vm) {
					return func(a_buffer, a_bufferCount, a_format, a_scriptName, a_objectName);
				}

				if (vm->TypeIsValid(a_scriptName)) {
					RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> info;
					// DIVERGENCE (compat): PT NG uses `info` without checking it
					if (vm->GetScriptObjectType1(a_scriptName, info) && info) {
						const auto newScriptName = PrintScriptInfoInheritance(info.get());
						if (Fits(a_bufferCount, a_format, newScriptName.c_str(), a_objectName)) {
							return func(a_buffer, a_bufferCount, a_format, newScriptName.c_str(), a_objectName);
						}
					}
					return func(a_buffer, a_bufferCount, a_format, a_scriptName, a_objectName);
				}

				constexpr auto newFormat = "Script %s cannot be bound to %s because the script does not exist or is not currently loaded";
				if (Fits(a_bufferCount, newFormat, a_scriptName, a_objectName)) {
					return func(a_buffer, a_bufferCount, newFormat, a_scriptName, a_objectName);
				}
				return func(a_buffer, a_bufferCount, a_format, a_scriptName, a_objectName);
			}

			static inline REL::Relocation<decltype(thunk)> func;

			static void Install()
			{
				const REL::Relocation<std::uintptr_t> target{ REL::RelocationID(52730, 53574), REL::VariantOffset(0x3B2, 0x52C, 0x3B2) };
				if (!VerifySite("BaseTypeMismatch", target, kCallRel32, { 0xE8, 0x3F, 0x43, 0x7E, 0xFF })) {
					return;
				}
				util::write_thunk_call<BaseTypeMismatch>(target.address());

				logger::info("[compat] BaseTypeMismatch hooked at offset {:x}", target.offset());
			}
		};
	}

	void Install()
	{
		logger::info("[compat] Installing game-side fixes ported from Papyrus Tweaks NG 4.1.1 (settings fixed to the modpack's PapyrusTweaks.ini)");

		// Same order as PT NG 4.1.1 ModifyHooks::InstallHooks (ModifyHooks.h:392-421) then LoggerHooks::InstallHooks
		if constexpr (settings::kFixToggleScriptsCommand) {
			FixToggleScriptsSaveHook::Install();
			FixToggleScriptsDumpHook::Install();
		}
		if constexpr (settings::kFixIsHostileToActorCrash) {
			FixIsHostileToActorCrash::Install();
		}
		if constexpr (settings::kStackDumpTimeoutMS > 0) {
			StackDumpTimeoutHook::Install();
		}
		if constexpr (settings::kEnableDocStrings || settings::kEnableDebugInformation) {
			EnableLoadDebugInformationAndDocStrings::Install();
		}
		if constexpr (settings::kImproveBaseTypeMismatchLogs) {
			BaseTypeMismatch::Install();
		}

		const auto& trampoline = SKSE::GetTrampoline();
		logger::info("[compat] Trampoline: {} of {} bytes used", trampoline.allocated_size(), trampoline.allocated_size() + trampoline.free_size());
	}

	namespace
	{
		// [VMCatchUp] Mode from Data/SKSE/Plugins/PapyrusCatchUp.ini, read the way Papyrus Catch-Up reads it (Plugin.cpp ReadValue/ReadCatchUpMode:
		// path = game folder/Data/SKSE/Plugins, an inline ';' or '#' comment and trailing blanks dropped, missing or empty = off). Under MO2 the
		// virtual file system serves the winning copy of the ini. Returns "" when the key is missing
		std::string ReadCatchUpMode()
		{
			const auto path = std::filesystem::path(std::wstring{ REL::Module::get().filePath() }).parent_path() / L"Data" / L"SKSE" / L"Plugins" / L"PapyrusCatchUp.ini";
			std::ifstream file(path);
			if (!file) {
				return {};
			}
			const auto trim = [](std::string a_text) {
				const auto first = a_text.find_first_not_of(" \t\r");
				if (first == std::string::npos) {
					return std::string{};
				}
				return a_text.substr(first, a_text.find_last_not_of(" \t\r") - first + 1);
			};
			const auto iequals = [](std::string_view a_lhs, std::string_view a_rhs) {
				return a_lhs.size() == a_rhs.size() && _strnicmp(a_lhs.data(), a_rhs.data(), a_lhs.size()) == 0;
			};
			bool        inSection = false;
			std::string mode;
			for (std::string line; std::getline(file, line);) {
				line = trim(line);
				if (line.empty() || line.front() == ';' || line.front() == '#') {
					continue;
				}
				if (line.front() == '[') {
					// like GetPrivateProfileString: the name is the text between '[' and ']', blanks trimmed; anything after ']' is ignored
					const auto close = line.find(']');
					inSection = close != std::string::npos && iequals(trim(line.substr(1, close - 1)), "VMCatchUp");
					continue;
				}
				const auto eq = line.find('=');
				if (!inSection || eq == std::string::npos || !iequals(trim(line.substr(0, eq)), "Mode")) {
					continue;
				}
				auto value = line.substr(eq + 1);
				if (const auto comment = value.find_first_of(";#"); comment != std::string::npos) {
					value.erase(comment);
				}
				mode = trim(value);
				break;  // GetPrivateProfileString returns the first match
			}
			return mode;
		}
	}

	void OnPostLoad()
	{
		if (REX::W32::GetModuleHandleW(L"PapyrusTweaks.dll") != nullptr) {
			logger::warn("[compat] PapyrusTweaks.dll is loaded as well. Its VM hooks do nothing under Open Papyrus and its game-side fixes are already in this build "
						 "(they would patch the same game code twice). Disable 'Papyrus Tweaks NG' and 'Papyrus Tweaks NG - Ini' in MO2.");
		}

		// Review fix: Papyrus Catch-Up (carried/accelerate) runs extra Open Papyrus Update passes in one frame, so "one vanilla-paced call per stack per
		// Update" would become up to 1 + MaxExtraCycles per frame, and its read-only safety check hooks vanilla VM code Open Papyrus no longer runs.
		// The compat package overrides it with Mode=off; this line shows whether that override won
		if (REX::W32::GetModuleHandleW(L"PapyrusCatchUp.dll") != nullptr) {
			const auto mode = ReadCatchUpMode();
			if (mode.empty() || _stricmp(mode.c_str(), "off") == 0) {
				logger::info("[compat] PapyrusCatchUp.dll is loaded with [VMCatchUp] Mode={} (no extra VM cycles): OK", mode.empty() ? "<not set> = off" : mode);
			} else if (_stricmp(mode.c_str(), "carried") != 0 && _stricmp(mode.c_str(), "accelerate") != 0) {
				logger::info("[compat] PapyrusCatchUp.dll is loaded with [VMCatchUp] Mode={}: not a mode Papyrus Catch-Up knows, it stays off: OK", mode);
			} else {
				logger::warn("[compat] PapyrusCatchUp.dll is loaded with [VMCatchUp] Mode={}: it runs extra Open Papyrus Update passes per frame, so vanilla-paced "
							 "calls can run up to 1 + MaxExtraCycles times per frame. Set Mode=off (the compat package's PapyrusCatchUp.ini must win in MO2).",
					mode);
			}
		}
	}
}
