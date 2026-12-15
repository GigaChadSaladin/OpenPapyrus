#include "compat/ScriptCrashContext.h"

#include "Version.h"

#include <atomic>
#include <filesystem>

#ifndef NOMINMAX
#	define NOMINMAX
#endif
#include <windows.h>

// DIVERGENCE (jjamppong compat v1.3): see ScriptCrashContext.h for the why. Everything reachable from OnVectoredException runs inside an
// exception dispatch on the faulting thread: no heap, no logger, no lock, no CRT formatting, no C++ exceptions. Memory that may be stale or
// freed (stack, frames, functions, objects) is only read inside __try/__except

namespace compat::crashctx
{
	namespace
	{
		constexpr std::uint32_t  kMaxFrames = 8;             // frames printed, top first
		constexpr std::size_t    kMaxNameLength = 128;       // a corrupt name cannot run the text off
		constexpr std::uint32_t  kBurstWrites = 64;          // writes before the 1 s rate limit starts
		constexpr std::uint64_t  kRateLimitMs = 1000;        // then at most one write per second (the last write before a crash still lands
		                                                     // unless a handled-exception storm runs in the same second)
		constexpr std::uint64_t  kSelfHandleOffset = 0x20;   // Object::handleRef._handle (CommonLibSSE-NG RE/O/Object.h "// 20"); read raw, GetHandle() spins on a lock
		constexpr std::uint64_t  kEmptyHandleType = 0xFFFF;  // upper 32 bits of an unbound handle (SkyrimVM handle policy EmptyHandle). INFERRED
		constexpr std::uintptr_t kRawTypeObject = 1;         // TypeInfo::RawType::kObject (None object)
		constexpr std::uintptr_t kRawTypeArraysEnd = 16;     // TypeInfo::RawType::kArraysEnd: above it the raw type is the ObjectTypeInfo*, bit 0 = array

		static_assert(sizeof(RE::BSScript::Variable) == 0x10);  // TypeInfo (raw type) at 00, value at 08

		struct ModuleRange
		{
			const char*    name{ nullptr };
			std::uintptr_t begin{ 0 };
			std::uintptr_t end{ 0 };
		};

		// Filled once in Install, read-only afterwards
		HANDLE      outputFile = INVALID_HANDLE_VALUE;
		ModuleRange modules[2]{};

		// Handler state
		std::atomic<bool>          busy{ false };     // one writer at a time across threads. Taken with exchange, never waited on
		std::atomic<std::uint32_t> seenCount{ 0 };    // fatal-class exceptions raised while a Papyrus stack was recorded
		std::uint32_t              writeCount{ 0 };   // guarded by `busy`
		std::uint64_t              lastWriteTick{ 0 };  // guarded by `busy`
		std::uint32_t              skippedCount{ 0 };   // guarded by `busy`
		char                       text[8192];          // guarded by `busy`

		constinit thread_local bool inHandler = false;  // an exception raised by our own frame reads re-enters the vectored list on this thread

		// Fixed-buffer text writer. Silently truncates at capacity
		struct TextBuffer
		{
			char*       data;
			std::size_t capacity;
			std::size_t length;

			void Put(char a_char) noexcept
			{
				if (length < capacity) {
					data[length++] = a_char;
				}
			}

			void Put(const char* a_text, std::size_t a_maxLength = static_cast<std::size_t>(-1)) noexcept
			{
				if (a_text == nullptr) {
					a_text = "<null>";
				}
				for (std::size_t i = 0; a_text[i] != '\0' && i < a_maxLength; ++i) {
					Put(a_text[i]);
				}
			}

			void PutName(const char* a_name) noexcept
			{
				if (a_name == nullptr || a_name[0] == '\0') {
					Put("<none>");
					return;
				}
				Put(a_name, kMaxNameLength);
			}

			void PutHex(std::uint64_t a_value, std::uint32_t a_digits) noexcept
			{
				constexpr char kDigits[] = "0123456789ABCDEF";
				for (std::uint32_t i = a_digits; i > 0; --i) {
					Put(kDigits[(a_value >> ((i - 1) * 4)) & 0xF]);
				}
			}

			void PutDec(std::uint64_t a_value, std::uint32_t a_minDigits = 1) noexcept
			{
				char         digits[20];
				std::uint32_t count = 0;
				do {
					digits[count++] = static_cast<char>('0' + a_value % 10);
					a_value /= 10;
				} while (a_value != 0 && count < sizeof(digits));
				while (count < a_minDigits && count < sizeof(digits)) {
					digits[count++] = '0';
				}
				while (count > 0) {
					Put(digits[--count]);
				}
			}
		};

		bool IsFatalClass(DWORD a_code) noexcept
		{
			switch (a_code) {
			case 0xC0000005:  // EXCEPTION_ACCESS_VIOLATION
			case 0xC0000006:  // EXCEPTION_IN_PAGE_ERROR
			case 0xC000001D:  // EXCEPTION_ILLEGAL_INSTRUCTION
			case 0xC0000096:  // EXCEPTION_PRIV_INSTRUCTION
			case 0xC000008C:  // EXCEPTION_ARRAY_BOUNDS_EXCEEDED
			case 0xC0000094:  // EXCEPTION_INT_DIVIDE_BY_ZERO
			case 0xC0000095:  // EXCEPTION_INT_OVERFLOW
			case 0xC0000374:  // STATUS_HEAP_CORRUPTION
			case 0xC0000409:  // STATUS_STACK_BUFFER_OVERRUN (/GS, __fastfail when it reaches the handlers at all)
			case 0xC0000420:  // STATUS_ASSERTION_FAILURE
			case 0xC0000602:  // STATUS_FAIL_FAST_EXCEPTION
				return true;
			default:
				// 0xC00000FD (stack overflow) is left out on purpose, see ScriptCrashContext.h
				return false;
			}
		}

		void PutAddress(TextBuffer& a_out, std::uintptr_t a_address) noexcept
		{
			for (const auto& range : modules) {
				if (range.name != nullptr && a_address >= range.begin && a_address < range.end) {
					a_out.Put(range.name);
					a_out.Put("+0x");
					a_out.PutHex(a_address - range.begin, 7);
					a_out.Put(" (0x");
					a_out.PutHex(a_address, 16);
					a_out.Put(")");
					return;
				}
			}
			a_out.Put("0x");
			a_out.PutHex(a_address, 16);
		}

		// May fault on freed memory: only called inside __try. Not noexcept for that reason
		void PutSelf(TextBuffer& a_out, const RE::BSScript::Variable& a_self)
		{
			const auto* raw = reinterpret_cast<const std::uintptr_t*>(&a_self);
			const auto  rawType = raw[0];
			const auto  value = raw[1];

			const bool isObject = rawType == kRawTypeObject || (rawType >= kRawTypeArraysEnd && (rawType & 1) == 0);
			if (!isObject) {
				a_out.Put(rawType == 0 ? ", global" : ", self = <not an object>");
				return;
			}
			if (value == 0) {
				a_out.Put(", self = None");
				return;
			}

			const auto* object = reinterpret_cast<const RE::BSScript::Object*>(value);
			const auto  handle = *reinterpret_cast<const std::uint64_t*>(value + kSelfHandleOffset);
			a_out.Put(", self = ");
			if (handle == 0 || (handle >> 32) == kEmptyHandleType) {
				a_out.Put("unbound object");
			} else {
				// A form handle is (type << 32) | FormID. For an alias or active effect the low half is the owning quest / effect owner, the full handle tells which
				a_out.Put("FormID 0x");
				a_out.PutHex(handle & 0xFFFFFFFF, 8);
			}
			a_out.Put(" [");
			const auto* type = object->type.get();
			a_out.PutName(type != nullptr ? type->GetName() : nullptr);
			a_out.Put("] (handle 0x");
			a_out.PutHex(handle, 16);
			a_out.Put(")");
		}

		// Every read that may fault (stack, frames, functions, objects) is made in a noinline CALLEE of the function that holds the __try, never in
		// that function's own frame. LLVM does not model asynchronous exceptions under /EHsc: a fault raised by an instruction of the __try function
		// itself is not caught (checked with this toolchain, clang-cl 20.1.8 /EHsc /O2: a bad load written inside __try killed the process, the same
		// load in a noinline callee was caught). PutStackHeader and PutFrame are those callees; PutSelf is only reached through PutFrame

		// "Papyrus stack N (M frames), top first:" Returns the top frame. May fault on freed memory: only called from PutStack's __try
		__declspec(noinline) const RE::BSScript::StackFrame* PutStackHeader(TextBuffer& a_out, const RE::BSScript::Stack* a_stack)
		{
			a_out.Put("Papyrus stack ");
			a_out.PutDec(a_stack->stackID);
			a_out.Put(" (");
			a_out.PutDec(a_stack->frames);
			a_out.Put(" frames), top first:\r\n");
			return a_stack->top;
		}

		// "[Script].Function() line N, self = ..." line. Returns the caller frame. May fault on freed memory: only called from PutStack's __try
		__declspec(noinline) const RE::BSScript::StackFrame* PutFrame(TextBuffer& a_out, const RE::BSScript::StackFrame* a_frame)
		{
			const RE::BSScript::StackFrame* previous = a_frame->previousFrame;
			const RE::BSScript::IFunction*   function = a_frame->owningFunction.get();
			a_out.Put("  [");
			if (function == nullptr) {
				a_out.Put("<no function>]");
			} else {
				a_out.PutName(function->GetObjectTypeName().c_str());
				a_out.Put("].");
				a_out.PutName(function->GetName().c_str());
				a_out.Put("()");
				if (function->GetIsNative()) {
					a_out.Put(" (native)");
				} else {
					std::uint32_t line = 0;
					if (function->TranslateIPToLineNumber(a_frame->instructionPointer, line)) {
						a_out.Put(" line ");
						a_out.PutDec(line);
					} else {
						a_out.Put(" line ?");
					}
				}
			}
			PutSelf(a_out, a_frame->self);
			a_out.Put("\r\n");
			return previous;
		}

		// Holds no object with a destructor and is not noexcept (no C++ cleanup or terminate scope in a function with __try). Not inlined: keeps the
		// __try region out of the noexcept callers. Its __try bodies are calls only (see above)
		__declspec(noinline) void PutStack(TextBuffer& a_out, const RE::BSScript::Stack* a_stack)
		{
			const RE::BSScript::StackFrame* frame = nullptr;
			__try {
				frame = PutStackHeader(a_out, a_stack);
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				a_out.Put("Papyrus stack: <unreadable>\r\n");
				return;
			}

			for (std::uint32_t i = 0; frame != nullptr && i < kMaxFrames; ++i) {
				__try {
					frame = PutFrame(a_out, frame);
				} __except (EXCEPTION_EXECUTE_HANDLER) {
					a_out.Put(" <rest of the frame unreadable>\r\n");
					return;
				}
			}
			if (frame != nullptr) {
				a_out.Put("  ... more frames not shown\r\n");
			}
		}

		void PutHeader(TextBuffer& a_out) noexcept
		{
			a_out.Put(Project::NAME.data());
			a_out.Put(" ");
			a_out.Put(Project::Version::NAME.data());
			a_out.Put(" + jjamppong compat: Papyrus stack of the thread that raised the exception below\r\n");
		}

		void WriteText(const TextBuffer& a_text) noexcept
		{
			LARGE_INTEGER start{};
			DWORD         written = 0;
			if (::SetFilePointerEx(outputFile, start, nullptr, FILE_BEGIN)) {
				::WriteFile(outputFile, a_text.data, static_cast<DWORD>(a_text.length), &written, nullptr);
				::SetEndOfFile(outputFile);
			}
		}

		void WriteSnapshot(const EXCEPTION_RECORD& a_record, const ThreadScript& a_script, std::uint32_t a_seen) noexcept
		{
			// Rate limit (see kBurstWrites). Kept under `busy`, so plain variables are enough
			const auto now = ::GetTickCount64();
			if (writeCount >= kBurstWrites && now - lastWriteTick < kRateLimitMs) {
				++skippedCount;
				return;
			}
			++writeCount;
			lastWriteTick = now;

			TextBuffer out{ text, sizeof(text), 0 };
			PutHeader(out);
			out.Put("FIRST CHANCE: written when the exception was raised, before any handler ran. If the game kept running after this time, the exception\r\n"
					"was handled and this is NOT a crash. If the game crashed, the Crash Logger log of the same time names the same exception address.\r\n\r\n");

			SYSTEMTIME time{};
			::GetSystemTime(&time);
			out.Put("Time (UTC): ");
			out.PutDec(time.wYear, 4);
			out.Put('-');
			out.PutDec(time.wMonth, 2);
			out.Put('-');
			out.PutDec(time.wDay, 2);
			out.Put(' ');
			out.PutDec(time.wHour, 2);
			out.Put(':');
			out.PutDec(time.wMinute, 2);
			out.Put(':');
			out.PutDec(time.wSecond, 2);
			out.Put('.');
			out.PutDec(time.wMilliseconds, 3);
			out.Put("\r\n");

			out.Put("Exception 0x");
			out.PutHex(a_record.ExceptionCode, 8);
			out.Put(" at ");
			PutAddress(out, reinterpret_cast<std::uintptr_t>(a_record.ExceptionAddress));
			if ((a_record.ExceptionCode == 0xC0000005 || a_record.ExceptionCode == 0xC0000006) && a_record.NumberParameters >= 2) {
				const auto operation = a_record.ExceptionInformation[0];
				out.Put(operation == 0 ? ", reading 0x" : operation == 1 ? ", writing 0x" : ", executing 0x");
				out.PutHex(a_record.ExceptionInformation[1], 16);
			}
			out.Put("\r\n");

			out.Put("Thread ");
			out.PutDec(::GetCurrentThreadId());
			out.Put(a_script.kind == ScopeKind::kTasklet ? ", running a Papyrus tasklet slice" : ", running a native call made by the VM");
			out.Put("\r\nFatal-class exceptions during a Papyrus call so far in this session: ");
			out.PutDec(a_seen);
			if (skippedCount != 0) {
				out.Put(" (");
				out.PutDec(skippedCount);
				out.Put(" not written, rate limit)");
			}
			out.Put("\r\n\r\n");

			PutStack(out, a_script.stack);

			out.Put("\r\nThe line of the top script frame is where that frame last called a function (exact while a native it called is running) or where\r\n"
					"its current tasklet slice started. FormID = low 32 bits of the object handle.\r\n");

			WriteText(out);
		}

		LONG NTAPI OnVectoredException(EXCEPTION_POINTERS* a_info) noexcept
		{
			const auto* record = a_info != nullptr ? a_info->ExceptionRecord : nullptr;
			if (record == nullptr || !IsFatalClass(record->ExceptionCode)) {
				return EXCEPTION_CONTINUE_SEARCH;
			}

			const ThreadScript script = currentScript;
			if (script.stack == nullptr || inHandler) {
				return EXCEPTION_CONTINUE_SEARCH;
			}

			inHandler = true;
			const auto seen = seenCount.fetch_add(1, std::memory_order_relaxed) + 1;
			if (!busy.exchange(true, std::memory_order_acquire)) {
				WriteSnapshot(*record, script, seen);
				busy.store(false, std::memory_order_release);
			}
			inHandler = false;

			// Never handle anything: the game's own handlers and Crash Logger decide what happens next
			return EXCEPTION_CONTINUE_SEARCH;
		}

		ModuleRange GetModuleRange(HMODULE a_module, const char* a_name) noexcept
		{
			if (a_module == nullptr) {
				return {};
			}
			const auto base = reinterpret_cast<std::uintptr_t>(a_module);
			const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
			const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + static_cast<std::uintptr_t>(dos->e_lfanew));
			return { a_name, base, base + nt->OptionalHeader.SizeOfImage };
		}

#ifdef JJ_TEST_CRASH
		// Debug-only natives that fault on purpose (CMake option JJ_TEST_CRASH, OFF by default). See ScriptCrashContext.h for the test script
		namespace test
		{
			constexpr auto kScript = "OpenPapyrusJJTest"sv;

			// A call, so the __try below catches it without /EHa
			__declspec(noinline) void RaiseAccessViolation()
			{
				volatile std::uintptr_t badAddress = 0x8;
				*reinterpret_cast<volatile std::int32_t*>(static_cast<std::uintptr_t>(badAddress)) = 1;
			}

			// Not noexcept, no C++ objects: holds a __try
			void RaiseCaughtAccessViolation()
			{
				__try {
					RaiseAccessViolation();
				} __except (EXCEPTION_EXECUTE_HANDLER) {
				}
			}

			std::int32_t Run(std::int32_t a_mode, const char* a_where)
			{
				logger::warn("[compat] JJ_TEST_CRASH: {} mode {} ({})", a_where, a_mode, a_mode == 1 ? "real access violation, the game will crash" : "caught access violation");
				if (a_mode == 1) {
					RaiseAccessViolation();
				} else {
					RaiseCaughtAccessViolation();
				}
				return a_mode;
			}

			std::int32_t CrashOnTasklet(RE::StaticFunctionTag*, std::int32_t a_mode) { return Run(a_mode, "CrashOnTasklet"); }
			std::int32_t CrashOnUpdateThread(RE::StaticFunctionTag*, std::int32_t a_mode) { return Run(a_mode, "CrashOnUpdateThread"); }

			bool Bind(RE::BSScript::IVirtualMachine* a_vm)
			{
				a_vm->RegisterFunction("CrashOnTasklet"sv, kScript, CrashOnTasklet, true);
				a_vm->RegisterFunction("CrashOnUpdateThread"sv, kScript, CrashOnUpdateThread, false);
				logger::warn("[compat] JJ_TEST_CRASH build: registered {}.CrashOnTasklet / CrashOnUpdateThread. Never ship this build", kScript);
				return true;
			}
		}
#endif
	}

	void Install()
	{
		const auto directory = SKSE::log::log_directory();
		if (!directory) {
			logger::warn("[compat] Papyrus crash context: SKSE log folder not found, disabled");
			return;
		}

		// Keep the previous session's file: the user usually reads it after restarting the game
		const auto path = *directory / L"OpenPapyrus_LastScript.log";
		const auto previousPath = *directory / L"OpenPapyrus_LastScript.prev.log";
		::MoveFileExW(path.c_str(), previousPath.c_str(), MOVEFILE_REPLACE_EXISTING);

		outputFile = ::CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (outputFile == INVALID_HANDLE_VALUE) {
			// path.string() could throw for a non-ANSI Documents path, so the name only
			logger::warn("[compat] Papyrus crash context: cannot create OpenPapyrus_LastScript.log in the SKSE log folder (error {}), disabled", ::GetLastError());
			return;
		}

		{
			TextBuffer out{ text, sizeof(text), 0 };
			PutHeader(out);
			out.Put("No fatal-class exception was raised during a Papyrus call in this session (so far).\r\n");
			WriteText(out);
		}

		modules[0] = GetModuleRange(::GetModuleHandleW(nullptr), "SkyrimSE.exe");
		HMODULE self = nullptr;
		if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&outputFile), &self)) {
			modules[1] = GetModuleRange(self, "OpenPapyrus.dll");
		}

		// 0 = call last: any vectored handler that fixes the exception runs before us and we never see it
		if (::AddVectoredExceptionHandler(0, &OnVectoredException) == nullptr) {
			logger::warn("[compat] Papyrus crash context: AddVectoredExceptionHandler failed, disabled");
			::CloseHandle(outputFile);
			outputFile = INVALID_HANDLE_VALUE;
			return;
		}
		logger::info("[compat] Papyrus crash context: on. A fatal-class exception during a Papyrus call writes OpenPapyrus_LastScript.log in the SKSE log folder");

#ifdef JJ_TEST_CRASH
		SKSE::GetPapyrusInterface()->Register(test::Bind);
#endif
	}
}
