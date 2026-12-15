#include "CompatibilityHelper.h"
#include <unordered_map>

#undef GetObject

using namespace RE;

// jjamppong compat v1.3: ported from upstream 1.1.0 (4d21f90). Fork changes are marked DIVERGENCE (jjamppong compat v1.3)
namespace
{
	std::vector<std::pair<BSFixedString, BSFixedString>>& GetPollingFunctions()
	{
		// These functions are known to be used for polling after calling starting logic
		// DIVERGENCE (jjamppong compat v1.3): the only copy of this list in the fork. It is the same 8 readers as Open Papyrus 1.0.2's
		// `pollingFunctions` (VirtualMachine.cpp, removed), so the union of both lists is this list. 1.0.2 matched with _stricmp; the
		// BSFixedString compare below is the same, the game's string pool is case-insensitive (equal-ignoring-case strings share one entry)
		static std::vector<std::pair<BSFixedString, BSFixedString>> pollingFunctions{
			{ "UI", "IsMenuOpen" },                              // Polling for opening menu
			{ "Utility", "IsInMenuMode" },                       // Polling for opening menu (OpenInventory, ShowBarterMenu, Activate on a container)
			{ "ObjectReference", "IsInDialogueWithPlayer" },     // Polling for dialogue to start after Activate on an actor
			{ "ObjectReference", "GetAnimationVariableBool" },   // Polling for an animation to start after DrawWeapon, SheatheWeapon, SendAnimationEvent
			{ "ObjectReference", "GetAnimationVariableInt" },    // Same as the Bool variant
			{ "ObjectReference", "GetAnimationVariableFloat" },  // Same as the Bool variant
			{ "ObjectReference", "GetOpenState" },               // Polling for a door to start moving after Activate
			{ "Scene", "IsPlaying" },                            // Polling for a scene to start after Scene.Start
			// DIVERGENCE (jjamppong compat v1.3): two readers that the modpack's scripts poll in loops with no Wait or other paced call, so each
			// iteration took one frame in vanilla (neither is tasklet-callable there). Fast, such a loop runs all its iterations inside one update window
			// (case 190, work/c190/improve/polling/busy_poll_scan.py over 48,780 scripts):
			// - USSEP FXWitchlightAttachSCRIPT.OnEffectStart (up to 50 checks) and SprigganSwarmActorSCRIPT.OnEffectStart (Script Optimizations and
			//   Fixes, up to 10) give up before the 3D loads and never play their attach effect; USSEP MannequinActivatorSCRIPT.ResetPosition spins
			// - Immersive Interactions AR_QuestScript.fFriend / OnControlUp spin, unbounded, while the follower is doing a favor
			{ "ObjectReference", "Is3DLoaded" },  // Polling for 3D to load after an effect starts or after MoveTo
			{ "Actor", "IsDoingFavor" }           // Polling for a follower's favor (command) mode to end
		};

		return pollingFunctions;
	}

	std::vector<std::pair<BSFixedString, BSFixedString>>& GetTimeSensitiveFunctions()
	{
		// These functions behave wrongly when their pairs run back-to-back (remove/add spell, remove/add perk)
		// See README. For simplicity and overkill safety, *any* of these calls blocks the others for the current frame, even though
		// vanilla blocks by the specific Actor
		static std::vector<std::pair<BSFixedString, BSFixedString>> timeSensitiveFunctions{
			{ "Actor", "RemoveSpell" },
			{ "Actor", "AddSpell" },
			{ "Actor", "RemovePerk" },
			{ "Actor", "AddPerk" },
			{ "Actor", "EquipItem" },
			{ "Actor", "UnequipItem" },
			{ "Actor", "UnequipItemSlot" },
			{ "Actor", "UnequipAll" }
		};

		return timeSensitiveFunctions;
	}

	std::vector<std::pair<BSFixedString, BSFixedString>>& GetMiscellaneousDelayFunctions()
	{
		static std::vector<std::pair<BSFixedString, BSFixedString>> functions{
			// Animation event ran a frame later than the frame `OnAnimationEvent` was queued, which is fast enough
			// to effectively cancel this event. Keep out of the update window to compensate. This single-frame delay
			// matches vanilla behavior under synthetic tests
			{ "Debug", "SendAnimationEvent" },
		};

		return functions;
	}

	// DIVERGENCE (jjamppong compat v1.3): which of the helper's lists a function is on, remembered per function and per thread (same reasoning
	// as GetCallPacing's cache in VirtualMachine.cpp: the lists are static and a native's names never change). Upstream compares the names
	// against every list entry on every call
	struct FunctionTraits
	{
		const char* className;
		const char* functionName;
		bool        polling;
		bool        miscellaneousDelay;
		bool        timeSensitive;
	};

	const FunctionTraits& GetTraits(const RE::BSScript::IFunction* a_function)
	{
		thread_local std::unordered_map<const RE::BSScript::IFunction*, FunctionTraits> cache;

		const auto& className = a_function->GetObjectTypeName();
		const auto& fnName = a_function->GetName();
		if (const auto it = cache.find(a_function); it != cache.end() && it->second.className == className.c_str() && it->second.functionName == fnName.c_str()) {
			return it->second;
		}

		const auto onList = [&](const std::vector<std::pair<BSFixedString, BSFixedString>>& a_list) {
			return std::ranges::any_of(a_list, [&](const std::pair<BSFixedString, BSFixedString>& a_pair) {
				return a_pair.first == className && a_pair.second == fnName;
			});
		};
		const FunctionTraits traits{ className.c_str(), fnName.c_str(), onList(GetPollingFunctions()), onList(GetMiscellaneousDelayFunctions()),
			onList(GetTimeSensitiveFunctions()) };
		return cache.insert_or_assign(a_function, traits).first->second;
	}
}

namespace Engine
{
	bool CompatibilityHelper::IsPollingFunction(const IFunction* a_function)
	{
		// DIVERGENCE (jjamppong compat v1.3): upstream's inline check from IsBlockedForUpdateWindow, made public for GetCallPacing
		if (!a_function->GetIsNative()) {
			return false;
		}

		return GetTraits(a_function).polling;
	}

	bool CompatibilityHelper::IsBlockedForUpdateWindow(const IFunction* a_function, const BSTSmartPointer<Stack>& a_stack) const
	{
		if (!a_function->GetIsNative()) {
			// All script function calls are fully compatible
			return false;
		}

		const FunctionTraits& traits = GetTraits(a_function);

		// DIVERGENCE (jjamppong compat v1.3): same check as upstream, through the shared IsPollingFunction. In this fork a reader never gets
		// here (GetCallPacing defers it before the hand-over), so this is a second line only
		const bool isPollingFunction = traits.polling;

		if (isPollingFunction) {
			return true;
		}

		const bool isMiscellaneousDelayFunction = traits.miscellaneousDelay;

		if (isMiscellaneousDelayFunction) {
			return true;
		}

		if (a_function->GetIsStatic()) {
			// Sensitive functions are all non-statics, no need to check further
			return false;
		}

		const bool isSensitiveFunction = traits.timeSensitive;

		if (isSensitiveFunction) {
			const auto selfObject = a_stack->top->self.GetObject();

			if (selfObject == nullptr) {
				return false;
			}

			BSSpinLockGuard guard(sensitiveObjectsLock);  // DIVERGENCE (jjamppong compat v1.3), see the header
			if (sensitiveObjectsCalled.contains(selfObject->GetHandle())) {
				// A sensitive function already ran on the object this update, delay the others to the next update
				return true;
			}
		}

		return false;
	}

	void CompatibilityHelper::NoteFunctionCall(const IFunction* a_function, const BSTSmartPointer<Stack>& a_stack)
	{
		if (!a_function->GetIsNative() || a_function->GetIsStatic()) {
			// Non-natives and statics currently are not worth nothing for anything, return early
			return;
		}

		if (!GetTraits(a_function).timeSensitive) {
			return;
		}

		const auto object = a_stack->top->self.GetObject();

		if (object != nullptr) {
			BSSpinLockGuard guard(sensitiveObjectsLock);  // DIVERGENCE (jjamppong compat v1.3), see the header
			sensitiveObjectsCalled.insert(object->GetHandle());
		}
	}

	void CompatibilityHelper::MarkUpdateStart()
	{
		BSSpinLockGuard guard(sensitiveObjectsLock);  // DIVERGENCE (jjamppong compat v1.3), see the header
		sensitiveObjectsCalled.clear();
	}

	void CompatibilityHelper::MarkUpdateEnd()
	{
		BSSpinLockGuard guard(sensitiveObjectsLock);  // DIVERGENCE (jjamppong compat v1.3), see the header
		sensitiveObjectsCalled.clear();
	}
}
