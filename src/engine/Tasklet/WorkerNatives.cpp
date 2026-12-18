#include "WorkerNatives.h"

#include <unordered_map>
#include <unordered_set>

using namespace RE;

namespace Engine::WorkerNatives
{
	bool CanRunOnWorker(const BSScript::IFunction* a_function)
	{
		// Every entry needs a reason why it cannot collide with the frame loop
		static const std::unordered_map<BSFixedString, std::unordered_set<BSFixedString>> table{
			// SKSE: only touch SKSE's own locked object storage, and `Send` queues events on the VM. A stack that waits for the update thread between `Create`
			// and `Send` can be caught there by a save, which crashes SKSE (https://github.com/Nightfallstorm/OpenPapyrus/issues/29)
			{ "ModEvent", { "Create", "Send", "Release", "PushBool", "PushInt", "PushFloat", "PushString", "PushForm" } },
			// SKSE: same object storage and same crash on a save. `Send` moves the command to SKSE's UI queue, which has its own lock
			{ "UICallback", { "Create", "Send", "Release", "PushBool", "PushInt", "PushFloat", "PushString", "PushBoolA", "PushIntA", "PushFloatA", "PushStringA" } },
			// SKSE: same object storage and same crash on a save. `Run` is latent and not callable from tasklets, so it is not listed
			{ "SpawnerTask", { "Create", "AddSpawn", "Cancel" } }
		};

		const auto classIt = table.find(a_function->GetObjectTypeName());
		return classIt != table.end() && classIt->second.contains(a_function->GetName());
	}
}
