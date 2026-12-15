#pragma once

#include <array>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// DIVERGENCE (jjamppong compat v1): the Papyrus Tweaks NG 4.1.1 default "keep vanilla speed" rules, hard-coded (no INI).
//
// Papyrus Tweaks NG (bSpeedUpNativeCalls=true) ran every native that a tasklet called right away, except the ones its
// CallableFromTaskletInterceptHook::callableFromTaskletCheckIntercept (src/ExperimentalHooks.h:22-61) sent down the vanilla
// path (QueueFunctionCall, AE 104848: one call per Update per stack):
//   1. CanBeCalledFromTasklets() -> never excluded                                   (ExperimentalHooks.h:24-27)
//   2. native and latent (NativeFunctionBase::GetIsLatent) -> excluded              (ExperimentalHooks.h:29-35)
//   3. stack excluded with the PapyrusTweaks.DisableFastMode() script API -> excluded (ExperimentalHooks.h:37-43, not ported, see VirtualMachine.cpp)
//   4. GetObjectTypeName() equal (case-insensitive) to an excluded class -> excluded  (ExperimentalHooks.h:45-49)
//   5. GetName() starting (case-insensitive) with an excluded prefix -> excluded     (ExperimentalHooks.h:51-55)
// The two lists below are byte-for-byte the defaults of PapyrusTweaks 4.1.1 src/Settings.h:49 and :51, which are also the values of
// sScriptClassExclusions / sScriptMethodPrefixesToExclude in the modpack's PapyrusTweaks.ini.
// Checked by work/c190/parts/A-tools/diff_ptng_lists.py (case 190): keep them identical, do not reformat.
namespace Engine::BSScript::Internal::VanillaPacing
{
	inline constexpr std::string_view kScriptClassExclusions{ "UI, ConsoleUtil, PO3_SKSEFunctions, MfgConsole, MFGConsoleFunc, Input, Debug, Utility, PapyrusTweaks, Quest" };

	inline constexpr std::string_view kScriptMethodPrefixesToExclude{
		"Activate, Add, Advance, Allow, Attach, Apply, Block, Cast, Change, Clear, Close, Complete, Create, Damage, Delete, Disable, Disallow, Dismount, Dispel, DoCombatSpellApply, Draw, Drop, Enable, End, Equip, Evaluate, Fade, Fail, Fire, Force, GetAnimation, GetQuest, Hide, Hold, Ignore, Increment, Keep, Kill, Knock, Learn, Load, Lock, Mod, Move, Mute, Open, Place, Play, Pop, Precache, Process, Push, Queue, Quit, Regenerate, Register, Release, RemoteCast, Remove, Request, Reset, Restore, Resurrect, Revert, Save, Say, Send, Serve, Set, Shake, Sheath, Show, Start, Stop, Teach, TempClone, Tether, Toggle, Translate, Trap, Trigger, Try, Unequip, Unlock, UnMute, UnPause, Update, Unregister"
	};

	// PT NG InitBlacklist (ExperimentalHooks.h:63-90): an empty setting gives no entries, otherwise every space and tab is removed and the rest
	// is split on ',' (std::getline loop, so "a,,b" or a trailing ',' would give an empty entry, as in PT NG)
	inline std::vector<std::string> ParseList(std::string_view a_list)
	{
		std::vector<std::string> entries;
		if (a_list.empty()) {
			return entries;
		}

		std::string trimmed;
		trimmed.reserve(a_list.size());
		for (const char ch : a_list) {
			if (ch != ' ' && ch != '\t') {
				trimmed.push_back(ch);
			}
		}

		std::size_t start = 0;
		while (true) {
			const auto comma = trimmed.find(',', start);
			if (comma == std::string::npos) {
				entries.emplace_back(trimmed.substr(start));
				break;
			}
			entries.emplace_back(trimmed.substr(start, comma - start));
			start = comma + 1;
		}
		return entries;
	}

	// PT NG string::iequals / istartsWith (src/Util.h:85-99): per-byte std::toupper on unsigned char
	inline unsigned char Upper(char a_ch)
	{
		return static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(a_ch)));
	}

	inline bool IEquals(std::string_view a_lhs, std::string_view a_rhs)
	{
		if (a_lhs.size() != a_rhs.size()) {
			return false;
		}
		for (std::size_t i = 0; i < a_lhs.size(); ++i) {
			if (Upper(a_lhs[i]) != Upper(a_rhs[i])) {
				return false;
			}
		}
		return true;
	}

	inline bool IStartsWith(std::string_view a_string, std::string_view a_prefix)
	{
		return a_prefix.size() <= a_string.size() && IEquals(a_string.substr(0, a_prefix.size()), a_prefix);
	}

	// The parsed lists. Same answers as PT NG's linear scans; prefixes are only bucketed by their upper-cased first byte so a lookup
	// compares a handful of entries instead of 88 (an entry can only match a name whose first byte upper-cases the same)
	class Rules
	{
	public:
		static const Rules& Get()
		{
			static const Rules rules;  // thread-safe static init, built on first use
			return rules;
		}

		[[nodiscard]] bool IsExcludedClass(std::string_view a_className) const
		{
			for (const auto& excludedClass : classes) {
				if (IEquals(a_className, excludedClass)) {
					return true;
				}
			}
			return false;
		}

		[[nodiscard]] bool HasExcludedPrefix(std::string_view a_functionName) const
		{
			if (hasEmptyPrefix) {
				return true;  // PT NG: istartsWith(x, "") is true for every name
			}
			if (a_functionName.empty()) {
				return false;
			}
			for (const auto& prefix : prefixBuckets[Upper(a_functionName.front())]) {
				if (IStartsWith(a_functionName, prefix)) {
					return true;
				}
			}
			return false;
		}

		[[nodiscard]] std::size_t ClassCount() const noexcept { return classes.size(); }
		[[nodiscard]] std::size_t PrefixCount() const noexcept { return prefixCount; }

	private:
		Rules() :
			classes(ParseList(kScriptClassExclusions))
		{
			for (auto& prefix : ParseList(kScriptMethodPrefixesToExclude)) {
				++prefixCount;
				if (prefix.empty()) {
					hasEmptyPrefix = true;
					continue;
				}
				const auto bucket = Upper(prefix.front());
				prefixBuckets[bucket].push_back(std::move(prefix));
			}
		}

		std::vector<std::string>                   classes;
		std::array<std::vector<std::string>, 256> prefixBuckets{};
		std::size_t                                prefixCount{ 0 };
		bool                                       hasEmptyPrefix{ false };
	};
}
