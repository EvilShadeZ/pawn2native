// Replaces a function of the server, such as amx_Exec, while it is running. Shared by loader.cpp and crashdetect.cpp, which
// include it after the open.mp SDK and the system headers.
#pragma once

static bool makeWritable(void *address) {
#ifdef _WIN32
	DWORD old;
	return VirtualProtect(address, 16, PAGE_EXECUTE_READWRITE, &old) != 0;
#else
	return !mprotect((void *)((size_t)address & ~(size_t)4095), 8192, PROT_READ | PROT_WRITE | PROT_EXEC);
#endif
}
// Sends every call of the function to the hook. Returns the way to call the original, or null if its start looks unfamiliar.
static void *hook(unsigned char *function, void *to) {
	unsigned char *memory;
	size_t length = 0;
	auto jump = [](unsigned char *from, void *target) {
		const int distance = (int)((unsigned char *)target - (from + 5));
		from[0] = 0xE9;
		memcpy(from + 1, &distance, 4);
	};
	if (function[0] == 0xE9) { // a plugin was here before
		int distance;
		memcpy(&distance, function + 1, 4);
		if (!makeWritable(function)) return nullptr;
		jump(function, to);
		return function + 5 + distance;
	}
	while (length < 5) {
		const unsigned char *c = function + length;
		if (c[0] >= 0x50 && c[0] <= 0x57) length += 1;                                      // push register
		else if ((c[0] == 0x89 || c[0] == 0x8B) && c[1] >= 0xC0) length += 2;               // mov register, register
		else if (c[0] == 0x83 && c[1] >= 0xC0) length += 3;                                 // sub esp, small number
		else if (c[0] == 0x81 && c[1] >= 0xC0) length += 6;                                 // sub esp, number
		else return nullptr;
	}
#ifdef _WIN32
	memory = (unsigned char *)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!memory) return nullptr;
#else
	memory = (unsigned char *)mmap(nullptr, 64, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (memory == MAP_FAILED) return nullptr;
#endif
	if (!makeWritable(function)) return nullptr;
	memcpy(memory, function, length);
	jump(memory + length, function + length);
	jump(function, to);
	return memory;
}

// The crashdetect plugin has to be the first in amx_Exec, and doesn't load if something else is there.
static bool crashdetectPlugin(IConfig &config) {
	std::vector<StringView> plugins(config.getStringsCount("pawn.legacy_plugins"));
	config.getStrings("pawn.legacy_plugins", Span<StringView>(plugins.data(), plugins.size()));
	for (StringView plugin : plugins) {
		const std::string path(plugin.data(), plugin.size());
		const size_t slash = path.find_last_of("/\\");
		if (!path.compare(slash == std::string::npos ? 0 : slash + 1, 11, "crashdetect")) return true;
	}
	return false;
}

// Both components hook amx_Exec, in any order. The loader's hook has to be the inner one, because it doesn't always go on to the
// interpreter. So the crashdetect component asks the loader to go first, if there is one that has this.
struct ExecHookExtension : public IExtension {
	PROVIDE_EXT_UID(0x7C41D0E95A3B62F8);
	virtual void install(IComponentList &components) = 0; // does nothing the second time
};
