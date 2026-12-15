#pragma once

#include <algorithm>
#include <cctype>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

// DIVERGENCE (jjamppong compat v1.2): natives of the Papyrus Tweaks NG excluded CLASSES (UI, ConsoleUtil, PO3_SKSEFunctions, MfgConsole,
// MFGConsoleFunc, Input, Debug, Utility, PapyrusTweaks, Quest) that only read static data or compute (no game-state change, not used to
// poll frame-dependent state, not latent). They are let through the class rule and run at Open Papyrus speed; the 88 name-prefix rule
// still applies to them afterwards (so e.g. Utility.Create*Array stays vanilla-paced through the "Create" prefix).
// Classified per function from the declaring .psc / native C++ source plus a scan of the modpack's loose .psc for polling loops,
// then adversarially re-checked (case 190, work/c190/v12/*.verified.json). Keys are "class.function", lower case, sorted.
namespace Engine::BSScript::Internal::VanillaPacing
{
	inline constexpr std::array<std::string_view, 133> kFastReadAllowlist{
		"consoleutil.getversion",
		"debug.getconfigname",
		"debug.getplatformname",
		"debug.getversionnumber",
		"input.getmappedcontrol",
		"input.getmappedkey",
		"papyrustweaks.getpapyrustweaksversion",
		"papyrustweaks.isnativecallspeedupactive",
		"po3_sksefunctions.arraystringcount",
		"po3_sksefunctions.canactorbedetected",
		"po3_sksefunctions.canactordetect",
		"po3_sksefunctions.generaterandomfloat",
		"po3_sksefunctions.generaterandomint",
		"po3_sksefunctions.getactivatechildren",
		"po3_sksefunctions.getactiveeffectspell",
		"po3_sksefunctions.getactiveplugins",
		"po3_sksefunctions.getactorcause",
		"po3_sksefunctions.getactorsoulsize",
		"po3_sksefunctions.getaddonmodels",
		"po3_sksefunctions.getallactorplayablespells",
		"po3_sksefunctions.getallquestobjectives",
		"po3_sksefunctions.getallqueststages",
		"po3_sksefunctions.getartobject",
		"po3_sksefunctions.getassociatedform",
		"po3_sksefunctions.getassociationtype",
		"po3_sksefunctions.getbaseammoenchantment",
		"po3_sksefunctions.getcellnorthrotation",
		"po3_sksefunctions.getconditionlist",
		"po3_sksefunctions.getcontentfromleveledactor",
		"po3_sksefunctions.getcontentfromleveleditem",
		"po3_sksefunctions.getcontentfromleveledspell",
		"po3_sksefunctions.getdeathitem",
		"po3_sksefunctions.getdoordestination",
		"po3_sksefunctions.geteditorlocationangle",
		"po3_sksefunctions.geteditorlocationx",
		"po3_sksefunctions.geteditorlocationy",
		"po3_sksefunctions.geteditorlocationz",
		"po3_sksefunctions.geteffectarchetypeasint",
		"po3_sksefunctions.geteffectarchetypeasstring",
		"po3_sksefunctions.getenchantmenttype",
		"po3_sksefunctions.getfootstepset",
		"po3_sksefunctions.getformeditorid",
		"po3_sksefunctions.getformfromeditorid",
		"po3_sksefunctions.getformmodname",
		"po3_sksefunctions.getfurnituretype",
		"po3_sksefunctions.getgamesettingbool",
		"po3_sksefunctions.gethazardart",
		"po3_sksefunctions.gethazardimod",
		"po3_sksefunctions.gethazardimodradius",
		"po3_sksefunctions.gethazardipds",
		"po3_sksefunctions.gethazardlifetime",
		"po3_sksefunctions.gethazardlight",
		"po3_sksefunctions.gethazardlimit",
		"po3_sksefunctions.gethazardradius",
		"po3_sksefunctions.gethazardsound",
		"po3_sksefunctions.gethazardspell",
		"po3_sksefunctions.gethazardtargetinterval",
		"po3_sksefunctions.getheadparttextureset",
		"po3_sksefunctions.getlightfade",
		"po3_sksefunctions.getlightfov",
		"po3_sksefunctions.getlightingtemplate",
		"po3_sksefunctions.getlightradius",
		"po3_sksefunctions.getlightrgb",
		"po3_sksefunctions.getlightshadowdepthbias",
		"po3_sksefunctions.getlighttype",
		"po3_sksefunctions.getlinkedchildren",
		"po3_sksefunctions.getmagiceffectsound",
		"po3_sksefunctions.getmembranefilltexture",
		"po3_sksefunctions.getmembraneholestexture",
		"po3_sksefunctions.getmembranepalettetexture",
		"po3_sksefunctions.getnthperk",
		"po3_sksefunctions.getpackageidles",
		"po3_sksefunctions.getpackagetype",
		"po3_sksefunctions.getpapyrusextenderversion",
		"po3_sksefunctions.getparentlocation",
		"po3_sksefunctions.getparticlefullcount",
		"po3_sksefunctions.getparticlepalettetexture",
		"po3_sksefunctions.getparticlepersistentcount",
		"po3_sksefunctions.getparticleshadertexture",
		"po3_sksefunctions.getperkcount",
		"po3_sksefunctions.getprimaryactorvalue",
		"po3_sksefunctions.getprojectilegravity",
		"po3_sksefunctions.getprojectileimpactforce",
		"po3_sksefunctions.getprojectilerange",
		"po3_sksefunctions.getprojectilespeed",
		"po3_sksefunctions.getprojectiletype",
		"po3_sksefunctions.getrefcount",
		"po3_sksefunctions.getrelationships",
		"po3_sksefunctions.getsecondaryactorvalue",
		"po3_sksefunctions.getsortednpcnames",
		"po3_sksefunctions.getspelltype",
		"po3_sksefunctions.getstoredsoulsize",
		"po3_sksefunctions.getvendorfaction",
		"po3_sksefunctions.getvendorfactioncontainer",
		"po3_sksefunctions.getwindspeedasfloat",
		"po3_sksefunctions.getwindspeedasint",
		"po3_sksefunctions.inttostring",
		"po3_sksefunctions.iseffectshaderflagset",
		"po3_sksefunctions.isforminmod",
		"po3_sksefunctions.isgeneratedform",
		"po3_sksefunctions.ishazardflagset",
		"po3_sksefunctions.isloaddoor",
		"po3_sksefunctions.ispluginfound",
		"po3_sksefunctions.isrecordflagset",
		"po3_sksefunctions.issurvivalmodeactive",
		"po3_sksefunctions.sortarraystring",
		"po3_sksefunctions.stringtoint",
		"quest.getalias",
		"quest.getaliasbyid",
		"quest.getaliasbyname",
		"quest.getaliases",
		"quest.getid",
		"quest.getnthalias",
		"quest.getnumaliases",
		"quest.getpriority",
		"utility.createaliasarray",
		"utility.createboolarray",
		"utility.createfloatarray",
		"utility.createformarray",
		"utility.createintarray",
		"utility.createstringarray",
		"utility.getinibool",
		"utility.getinifloat",
		"utility.getiniint",
		"utility.getinistring",
		"utility.randomfloat",
		"utility.randomint",
		"utility.resizealiasarray",
		"utility.resizeboolarray",
		"utility.resizefloatarray",
		"utility.resizeformarray",
		"utility.resizeintarray",
		"utility.resizestringarray"
	};

	// DIVERGENCE (jjamppong compat v1.3): per-stack cap on allowlisted calls. A stack may run at most this many allowlisted natives per VM Update
	// at Open Papyrus speed (only while the update window is open, where the pacing checks apply). The next one in the same Update is deferred to
	// the next Update exactly like a vanilla-paced call (VirtualMachine::ClaimFastReadCall / DeferFunctionCall); that Update starts with a fresh
	// budget (FlushDeferredCalls). So a stack gets at most this many allowlisted calls per frame, never fewer than vanilla's one.
	// Why: a reroll loop with no Wait (e.g. `while x == last; x = Utility.RandomInt(0, n); endwhile` over a list with one entry) would
	// otherwise keep the update window busy to its deadline every frame (case 190, synth #9: Vigilant, Glenmoril, Unslaad combat scripts).
	// Why 64: the v1.2 in-game benchmark (C190Bench LoopRandom, 60 Utility.RandomInt calls on one stack) finished within one frame and must
	// stay unaffected; a power of two just above it. A loop that needs more (e.g. shuffling an array of more than 64 entries) now spreads over
	// a few frames instead of one: still far faster than vanilla / PT NG (one call per frame). Raising it only weakens the guard, never unsafe
	inline constexpr std::uint32_t kMaxFastReadCallsPerStackPerUpdate = 64;

	inline bool IsFastReadAllowed(std::string_view a_className, std::string_view a_functionName)
	{
		std::string key;
		key.reserve(a_className.size() + 1 + a_functionName.size());
		for (const char ch : a_className) {
			key.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
		}
		key.push_back('.');
		for (const char ch : a_functionName) {
			key.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
		}
		return std::binary_search(kFastReadAllowlist.begin(), kFastReadAllowlist.end(), std::string_view{ key });
	}
}
