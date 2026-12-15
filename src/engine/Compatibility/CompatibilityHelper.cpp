#include "CompatibilityHelper.h"

#undef GetObject

using namespace RE;

namespace
{
	std::vector<std::pair<BSFixedString, BSFixedString>>& GetPollingFunctions()
	{
		// These functions are known to be used for polling after calling starting logic
		static std::vector<std::pair<BSFixedString, BSFixedString>> pollingFunctions{
			{ "UI", "IsMenuOpen" },                              // Polling for opening menu
			{ "Utility", "IsInMenuMode" },                       // Polling for opening menu (OpenInventory, ShowBarterMenu, Activate on a container)
			{ "ObjectReference", "IsInDialogueWithPlayer" },     // Polling for dialogue to start after Activate on an actor
			{ "ObjectReference", "GetAnimationVariableBool" },   // Polling for an animation to start after DrawWeapon, SheatheWeapon, SendAnimationEvent
			{ "ObjectReference", "GetAnimationVariableInt" },    // Same as the Bool variant
			{ "ObjectReference", "GetAnimationVariableFloat" },  // Same as the Bool variant
			{ "ObjectReference", "GetOpenState" },               // Polling for a door to start moving after Activate
			{ "Scene", "IsPlaying" }                             // Polling for a scene to start after Scene.Start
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
}

namespace Engine
{
	bool CompatibilityHelper::IsBlockedForUpdateWindow(const IFunction* a_function, const BSTSmartPointer<Stack>& a_stack) const
	{
		if (!a_function->GetIsNative()) {
			// All script function calls are fully compatible
			return false;
		}

		const auto& className = a_function->GetObjectTypeName();
		const auto& fnName = a_function->GetName();

		const bool isPollingFunction = std::ranges::any_of(GetPollingFunctions(), [&](const std::pair<BSFixedString, BSFixedString>& a_pair) {
			return a_pair.first == className && a_pair.second == fnName;
		});

		if (isPollingFunction) {
			return true;
		}

		const bool isMiscellaneousDelayFunction = std::ranges::any_of(GetMiscellaneousDelayFunctions(), [&](const std::pair<BSFixedString, BSFixedString>& a_pair) {
			return a_pair.first == className && a_pair.second == fnName;
		});

		if (isMiscellaneousDelayFunction) {
			return true;
		}

		if (a_function->GetIsStatic()) {
			// Sensitive functions are all non-statics, no need to check further
			return false;
		}

		const bool isSensitiveFunction = std::ranges::any_of(GetTimeSensitiveFunctions(), [&](const std::pair<BSFixedString, BSFixedString>& a_pair) {
			return a_pair.first == className && a_pair.second == fnName;
		});

		if (isSensitiveFunction) {
			const auto selfObject = a_stack->top->self.GetObject();

			if (selfObject == nullptr) {
				return false;
			}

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

		const auto& className = a_function->GetObjectTypeName();
		const auto& fnName = a_function->GetName();

		const bool isSensitiveFunction = std::ranges::any_of(GetTimeSensitiveFunctions(), [&](const std::pair<BSFixedString, BSFixedString>& a_pair) {
			return a_pair.first == className && a_pair.second == fnName;
		});

		if (!isSensitiveFunction) {
			return;
		}

		const auto object = a_stack->top->self.GetObject();

		if (object != nullptr) {
			sensitiveObjectsCalled.insert(object->GetHandle());
		}
	}

	void CompatibilityHelper::MarkUpdateStart()
	{
		sensitiveObjectsCalled.clear();
	}

	void CompatibilityHelper::MarkUpdateEnd()
	{
		sensitiveObjectsCalled.clear();
	}
}