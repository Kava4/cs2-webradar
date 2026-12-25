#include "pch.hpp"
#include "session_cache.hpp"
#include <iostream>
#include <mutex>
#include <unordered_map>
#include <winternl.h>
#include <psapi.h>

#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ntdll.lib")

namespace
{
	bool equals_ignore_case(const std::string_view str_1, const std::string_view str_2)
	{
		return (str_1.size() == str_2.size()) && std::equal(str_1.begin(), str_1.end(), str_2.begin(),
			[](const char a, const char b)
			{
				return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
			});
	}
}

bool c_memory::enable_debug_privilege()
{
	HANDLE token = nullptr;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
		return false;

	LUID luid{};
	if (!LookupPrivilegeValueW(nullptr, L"SeDebugPrivilege", &luid))
	{
		CloseHandle(token);
		return false;
	}

	TOKEN_PRIVILEGES tp{};
	tp.PrivilegeCount = 1;
	tp.Privileges[0].Luid = luid;
	tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
	const BOOL ok = AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), nullptr, nullptr);
	CloseHandle(token);
	return ok != FALSE && GetLastError() == ERROR_SUCCESS;
}

std::optional<uint64_t> c_memory::query_process_peb(const uint32_t pid)
{
	HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (!process)
		process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
	if (!process)
		return std::nullopt;

	using NtQueryInformationProcess_t = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
	const auto ntq = reinterpret_cast<NtQueryInformationProcess_t>(
		GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
	if (!ntq)
	{
		CloseHandle(process);
		return std::nullopt;
	}

	PROCESS_BASIC_INFORMATION pbi{};
	ULONG ret = 0;
	const LONG status = ntq(process, 0 /*ProcessBasicInformation*/, &pbi, sizeof(pbi), &ret);
	CloseHandle(process);
	if (!NT_SUCCESS(status) || pbi.PebBaseAddress == nullptr)
		return std::nullopt;

	return reinterpret_cast<uint64_t>(pbi.PebBaseAddress);
}

bool c_memory::read_memory(void* address, void* buffer, const size_t size)
{
	if (this->m_handle == nullptr || this->m_handle == INVALID_HANDLE_VALUE)
		return false;
	if (address == nullptr || buffer == nullptr || size == 0)
		return false;

	SIZE_T read = 0;
	return ReadProcessMemory(this->m_handle, address, buffer, size, &read) != FALSE && read == size;
}

bool c_memory::attach_cs2(std::string& error_out)
{
	const auto process_id = this->get_process_id("cs2.exe");
	if (!process_id.has_value())
	{
		error_out = "CS2 is not running.\n\nLaunch the game first, then press Start radar.";
		LOG_ERROR("failed to get process id for 'cs2.exe'");
		return false;
	}

	this->m_id = process_id.value();
	LOG_INFO("usermode: target cs2.exe PID=%u", this->m_id);

	if (this->enable_debug_privilege())
		LOG_INFO("SeDebugPrivilege enabled");
	else
		LOG_WARNING("SeDebugPrivilege NOT enabled err=0x%08X", GetLastError());

	if (this->m_handle && this->m_handle != INVALID_HANDLE_VALUE)
	{
		CloseHandle(this->m_handle);
		this->m_handle = nullptr;
	}

	const auto hijacked = this->hijack_handle();
	if (hijacked.has_value())
	{
		this->m_handle = hijacked.value();
		LOG_INFO("usermode: attached via handle hijack");
	}
	else
	{
		this->m_handle = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, this->m_id);
		if (!this->m_handle)
			this->m_handle = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, this->m_id);

		if (this->m_handle)
			LOG_INFO("usermode: attached via OpenProcess");
	}

	if (!this->m_handle || this->m_handle == INVALID_HANDLE_VALUE)
	{
		error_out =
			"Found CS2 but could not open a process handle.\n\n"
			"Run as Administrator.\n"
			"If VAC / anti-cheat is active, usermode ReadProcessMemory is often blocked.";
		LOG_ERROR("failed to open handle to cs2.exe (pid %u) err=0x%08X", this->m_id, GetLastError());
		this->m_handle = nullptr;
		return false;
	}

	if (const auto peb = this->query_process_peb(this->m_id); peb.has_value())
		this->m_process_peb = *peb;
	else
		this->m_process_peb = 0;

	LOG_INFO("usermode: handle=%p PEB=0x%llX", this->m_handle,
		static_cast<unsigned long long>(this->m_process_peb));
	return true;
}

bool c_memory::loader_ready() const
{
	return this->m_handle != nullptr
		&& this->m_handle != INVALID_HANDLE_VALUE
		&& this->m_id != 0;
}

bool c_memory::run_loader(std::string& error_out)
{
	if (!this->attach_cs2(error_out))
		return false;

	session_cache_t cache{};
	cache.version = 4;
	cache.pid = this->m_id;
	cache.process_dtb = 0;
	cache.system_cr3 = 0;
	cache.process_peb = this->m_process_peb;
	cache.process_eprocess = 0;
	cache.five_level = false;
	cache.created_utc = std::chrono::duration_cast<std::chrono::seconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();

	std::string cache_err;
	if (!session_cache::save(cache, cache_err))
		LOG_WARNING("loader: failed to write session_cache.json: %s", cache_err.c_str());

	if (!this->run_driver_communication_test())
	{
		error_out =
			"Usermode attach OK but memory smoke test failed (could not read client.dll MZ).\n\n"
			"CS2 may be protecting process memory from ReadProcessMemory.";
		return false;
	}

	LOG_INFO("loader: complete (usermode RPM, PID=%u)", this->m_id);
	return true;
}

bool c_memory::setup_from_session(std::string& error_out)
{
	if (this->loader_ready() && session_cache::pid_alive(this->m_id, "cs2.exe"))
		return true;

	return this->attach_cs2(error_out) && this->run_driver_communication_test();
}

bool c_memory::setup(std::string& error_out)
{
	if (this->loader_ready())
	{
		if (!session_cache::pid_alive(this->m_id, "cs2.exe"))
		{
			error_out = "CS2 process ended. Launch the game and press Start radar again.";
			if (this->m_handle && this->m_handle != INVALID_HANDLE_VALUE)
			{
				CloseHandle(this->m_handle);
				this->m_handle = nullptr;
			}
			this->m_id = 0;
			return false;
		}
		LOG_INFO("setup: reusing usermode handle (PID=%u)", this->m_id);
		return true;
	}

	return this->run_loader(error_out);
}

std::optional<uint32_t> c_memory::get_process_id(const std::string_view& process_name)
{
	const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE)
		return {};

	PROCESSENTRY32 process_entry = { 0 };
	process_entry.dwSize = sizeof(process_entry);

	if (Process32First(snapshot, &process_entry))
	{
		do
		{
			if (equals_ignore_case(process_entry.szExeFile, process_name))
			{
				const auto pid = process_entry.th32ProcessID;
				CloseHandle(snapshot);
				return pid;
			}
		} while (Process32Next(snapshot, &process_entry));
	}

	CloseHandle(snapshot);
	return {};
}

std::optional<void*> c_memory::hijack_handle()
{
	auto cleanup = [](std::vector<uint8_t>& handle_info, void*& process_handle)
	{
		handle_info.clear();

		if (process_handle != nullptr && process_handle != INVALID_HANDLE_VALUE)
		{
			CloseHandle(process_handle);
			process_handle = nullptr;
		}
	};

	const auto ntdll = GetModuleHandleA("ntdll.dll");
	if (!ntdll)
		return {};

	using fn_nt_query_system_information = long(__stdcall*)(unsigned long, void*, unsigned long, unsigned long*);
	const auto nt_query_system_information = reinterpret_cast<fn_nt_query_system_information>(GetProcAddress(ntdll, "NtQuerySystemInformation"));
	if (!nt_query_system_information)
		return {};

	using fn_nt_duplicate_object = long(__stdcall*)(void*, void*, void*, void**, unsigned long, unsigned long, unsigned long);
	const auto nt_duplicate_object = reinterpret_cast<fn_nt_duplicate_object>(GetProcAddress(ntdll, "NtDuplicateObject"));
	if (!nt_duplicate_object)
		return {};

	using fn_nt_open_process = long(__stdcall*)(void**, unsigned long, OBJECT_ATTRIBUTES*, CLIENT_ID*);
	const auto nt_open_process = reinterpret_cast<fn_nt_open_process>(GetProcAddress(ntdll, "NtOpenProcess"));
	if (!nt_open_process)
		return {};

	using fn_rtl_adjust_privilege = long(__stdcall*)(unsigned long, unsigned char, unsigned char, unsigned char*);
	const auto rtl_adjust_privilege = reinterpret_cast<fn_rtl_adjust_privilege>(GetProcAddress(ntdll, "RtlAdjustPrivilege"));
	if (!rtl_adjust_privilege)
		return {};

	uint8_t old_privilege = 0;
	rtl_adjust_privilege(0x14, 1, 0, &old_privilege);

	OBJECT_ATTRIBUTES object_attributes{};
	InitializeObjectAttributes(&object_attributes, nullptr, 0, nullptr, nullptr);

	std::vector<uint8_t> handle_info(sizeof(system_handle_info_t));
	std::pair<void*, void*> handle{ nullptr, nullptr };
	CLIENT_ID client_id{};

	unsigned long status = 0;
	do
	{
		handle_info.resize(handle_info.size() * 2);
		status = nt_query_system_information(0x10, handle_info.data(), static_cast<unsigned long>(handle_info.size()), nullptr);
	} while (status == 0xc0000004);

	if (!NT_SUCCESS(status))
	{
		cleanup(handle_info, handle.first);
		return {};
	}

	const auto system_handle_info = reinterpret_cast<system_handle_info_t*>(handle_info.data());
	for (uint32_t idx = 0; idx < system_handle_info->m_handle_count; ++idx)
	{
		const auto system_handle = system_handle_info->m_handles[idx];
		if (reinterpret_cast<void*>(system_handle.m_handle) == INVALID_HANDLE_VALUE || system_handle.m_object_type_number != 0x07)
			continue;

		client_id.UniqueProcess = reinterpret_cast<void*>(static_cast<uintptr_t>(system_handle.m_process_id));

		if (handle.first != nullptr && handle.first != INVALID_HANDLE_VALUE)
		{
			CloseHandle(handle.first);
			handle.first = nullptr;
		}

		const auto open_process = nt_open_process(&handle.first, PROCESS_DUP_HANDLE, &object_attributes, &client_id);
		if (!NT_SUCCESS(open_process))
			continue;

		const auto duplicate_object = nt_duplicate_object(handle.first, reinterpret_cast<void*>(static_cast<uintptr_t>(system_handle.m_handle)), GetCurrentProcess(), &handle.second, PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, 0, 0);
		if (!NT_SUCCESS(duplicate_object))
			continue;

		if (GetProcessId(handle.second) == this->m_id)
		{
			cleanup(handle_info, handle.first);
			return handle.second;
		}

		CloseHandle(handle.second);
		handle.second = nullptr;
	}

	cleanup(handle_info, handle.first);
	return {};
}

std::optional<c_address> c_memory::find_pattern(const std::string_view& module_name, const std::string_view& pattern)
{
	constexpr auto pattern_to_bytes = [](const std::string_view& pattern)
	{
		std::vector<int32_t> bytes;

		for (uint32_t idx = 0; idx < pattern.size(); ++idx)
		{
			switch (pattern[idx])
			{
				case '?':
					bytes.push_back(-1);
					break;
				case ' ':
					break;
				default:
				{
					if (idx + 1 < pattern.size())
					{
						uint32_t value = 0;
						if (const auto [ptr, ec] = std::from_chars(pattern.data() + idx, pattern.data() + idx + 2, value, 16); ec == std::errc())
						{
							bytes.push_back(static_cast<int32_t>(value));
							++idx;
						}
					}
					break;
				}
			}
		}

		return bytes;
	};

	const auto [module_base, module_size] = this->get_module_info(module_name);
	if (!module_base.has_value() || !module_size.has_value())
		return {};

	const auto module_data = std::make_unique<uint8_t[]>(*module_size);
	if (!this->read_t(*module_base, module_data.get(), *module_size))
		return {};

	const auto pattern_bytes = pattern_to_bytes(pattern);
	if (pattern_bytes.empty() || *module_size < pattern_bytes.size())
		return {};

	for (uint32_t idx = 0; idx + pattern_bytes.size() <= *module_size; ++idx)
	{
		bool found = true;
		for (uint32_t b_idx = 0; b_idx < pattern_bytes.size(); ++b_idx)
		{
			if (module_data[idx + b_idx] != pattern_bytes[b_idx] && pattern_bytes[b_idx] != -1)
			{
				found = false;
				break;
			}
		}

		if (found)
			return c_address(*module_base + idx);
	}

	return {};
}

std::pair<std::optional<uintptr_t>, std::optional<uintptr_t>> c_memory::get_module_info(const std::string_view& module_name)
{
	static std::mutex cache_mutex;
	static std::unordered_map<std::string, std::pair<uintptr_t, uintptr_t>> cache;

	std::string key(module_name);
	for (auto& c : key)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

	{
		std::lock_guard lock(cache_mutex);
		if (const auto it = cache.find(key); it != cache.end())
			return { it->second.first, it->second.second };
	}

	auto store = [&](uintptr_t base, uintptr_t size)
	{
		std::lock_guard lock(cache_mutex);
		cache[key] = { base, size };
		return std::make_pair(std::optional<uintptr_t>(base), std::optional<uintptr_t>(size));
	};

	// 1) Toolhelp
	{
		const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, this->m_id);
		if (snapshot != INVALID_HANDLE_VALUE)
		{
			MODULEENTRY32 module_entry = { 0 };
			module_entry.dwSize = sizeof(module_entry);
			if (Module32First(snapshot, &module_entry))
			{
				do
				{
					if (equals_ignore_case(module_entry.szModule, module_name))
					{
						const auto base = reinterpret_cast<uintptr_t>(module_entry.modBaseAddr);
						const auto size = static_cast<uintptr_t>(module_entry.modBaseSize);
						CloseHandle(snapshot);
						LOG_INFO("module '%.*s' via Toolhelp: base=0x%llX size=0x%llX",
							static_cast<int>(module_name.size()), module_name.data(),
							static_cast<unsigned long long>(base),
							static_cast<unsigned long long>(size));
						return store(base, size);
					}
				} while (Module32Next(snapshot, &module_entry));
			}
			CloseHandle(snapshot);
		}
		else
		{
			LOG_WARNING("CreateToolhelp32Snapshot(MODULE) failed err=0x%08X", GetLastError());
		}
	}

	// 2) EnumProcessModulesEx with our process handle
	if (this->m_handle && this->m_handle != INVALID_HANDLE_VALUE)
	{
		HMODULE mods[1024]{};
		DWORD needed = 0;
		if (EnumProcessModulesEx(static_cast<HANDLE>(this->m_handle), mods, sizeof(mods), &needed, LIST_MODULES_ALL))
		{
			const DWORD count = needed / sizeof(HMODULE);
			for (DWORD i = 0; i < count; ++i)
			{
				char name[MAX_PATH]{};
				if (!GetModuleBaseNameA(static_cast<HANDLE>(this->m_handle), mods[i], name, MAX_PATH))
					continue;
				if (!equals_ignore_case(name, module_name))
					continue;

				MODULEINFO info{};
				if (!GetModuleInformation(static_cast<HANDLE>(this->m_handle), mods[i], &info, sizeof(info)))
					continue;

				const auto base = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
				const auto size = static_cast<uintptr_t>(info.SizeOfImage);
				LOG_INFO("module '%.*s' via EnumProcessModulesEx: base=0x%llX size=0x%llX",
					static_cast<int>(module_name.size()), module_name.data(),
					static_cast<unsigned long long>(base),
					static_cast<unsigned long long>(size));
				return store(base, size);
			}
		}
		else
		{
			LOG_WARNING("EnumProcessModulesEx failed err=0x%08X", GetLastError());
		}
	}

	LOG_ERROR("module '%.*s' not found", static_cast<int>(module_name.size()), module_name.data());
	return {};
}

bool c_memory::run_driver_communication_test()
{
	std::cout << "[+] Running usermode memory smoke test..." << std::endl;

	if (!this->loader_ready())
	{
		std::cout << "[-] FAILED: no process handle." << std::endl;
		LOG_ERROR("smoke test FAILED: no process handle");
		return false;
	}

	const auto [client_base, client_size] = this->get_module_info("client.dll");
	if (!client_base.has_value() || *client_base == 0)
	{
		std::cout << "[-] FAILED: could not resolve client.dll base." << std::endl;
		LOG_ERROR("smoke test FAILED: client.dll base not resolved");
		return false;
	}

	std::cout << "[+] client.dll base: 0x" << std::hex << *client_base << std::dec << std::endl;

	uint16_t dos_header_magic = 0;
	if (!this->read_t(*client_base, &dos_header_magic, sizeof(dos_header_magic)))
	{
		std::cout << "[-] FAILED: ReadProcessMemory at client.dll base." << std::endl;
		LOG_ERROR("smoke test FAILED: RPM failed at 0x%llX", *client_base);
		return false;
	}

	if (dos_header_magic == 0x5A4D)
	{
		std::cout << "[+] SUCCESS: read MZ from client.dll" << std::endl;
		LOG_INFO("smoke test SUCCESS: MZ at client.dll 0x%llX", *client_base);
		return true;
	}

	std::cout << "[-] FAILED: unexpected magic 0x" << std::hex << dos_header_magic << std::dec << std::endl;
	LOG_ERROR("smoke test FAILED: magic=0x%04X", dos_header_magic);
	return false;
}
