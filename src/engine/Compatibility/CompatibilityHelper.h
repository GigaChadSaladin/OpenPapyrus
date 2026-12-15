#pragma once

#include <unordered_set>

// jjamppong compat v1.3: ported from upstream 1.1.0 (4d21f90 "add CompatibilityHelper for bad native function timings"). Fork changes are marked
// DIVERGENCE (jjamppong compat v1.3); everything else is upstream's code. How it fits the fork's PT NG pacing: see src/engine/Compatibility/README.md
namespace Engine
{
	using namespace RE;
	using namespace RE::BSScript;
	/**
	 * Logic to help OpenPapyrus slow down in specific cases as edge cases are found. This is a bandaid fix for existing scripts and compatibility of existing Skyrim functions
	 * TODO: Long-term, preferably fix the identified functions here and remove them here as they are fixed
	 * (example: `RemoveSpell` defers the actual removal, while `AddSpell` runs immediately. A hook could ensure both defer, or both run immediately in the correct order in all cases)
	 * Such fixes is outside Open Papyrus, and be best off as a `Open Papyrus Helper` mod. Fixing it this way will allow these compatibility pairings to be removed
	 * The actual design is still to be decided, and an argument can be made to keep such fixing in this repo
	 */
	class CompatibilityHelper
	{
	public:
		/**
		 * Checks under current conditions if a function can be invoked, or a delay is required to match vanilla
		 * @param a_function function to check
		 * @param a_stack stack the function calls under
		 * @return true if the function should be delayed to retry later. False if the function can be invoked now
		 */
		[[nodiscard]] bool IsBlockedForUpdateWindow(const IFunction* a_function, const BSTSmartPointer<Stack>& a_stack) const;

		/**
		 * Notes that a function was called in `Update` for tracking
		 * @param a_function The function that was called in `Update` or update window from `Update`
		 * @param a_stack The stack the function calls under
		 */
		void NoteFunctionCall(const IFunction* a_function, const BSTSmartPointer<Stack>& a_stack);

		/**
		 * DIVERGENCE (jjamppong compat v1.3): the polling reader list is shared with the fork's PT NG pacing (GetCallPacing in
		 * VirtualMachine.cpp), which replaced Open Papyrus 1.0.2's IsUsedForPolling. Keeping the one list here means a reader added for
		 * either path is paced by both
		 * @param a_function function to check
		 * @return true if the function is a native polling reader (UI.IsMenuOpen, Utility.IsInMenuMode, ...)
		 */
		[[nodiscard]] static bool IsPollingFunction(const IFunction* a_function);

		void MarkUpdateStart();

		void MarkUpdateEnd();

	private:
		// List of objects called in a given update pass, by handle.
		// Sensitive functions called to different handles are valid, but calls to the same object that are sensitive must delay
		std::unordered_set<VMHandle> sensitiveObjectsCalled{};
		// DIVERGENCE (jjamppong compat v1.3): guards `sensitiveObjectsCalled`. NoteFunctionCall runs for every non-tasklet AttemptFunctionCall,
		// and in this fork that is not only the update thread (ReturnFromLatent -> OnObjectFree(false) -> AttemptStackResume(false) runs on the
		// thread that completes the latent call, see the ClaimVanillaPacedCall comment in VirtualMachine.cpp). Leaf lock: nothing is called while held
		mutable BSSpinLock sensitiveObjectsLock;
	};
}
