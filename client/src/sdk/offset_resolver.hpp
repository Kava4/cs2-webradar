#pragma once
#include <algorithm>
#include <optional>
#include "dump_offsets.hpp"
#include "dump_interfaces.hpp"

namespace offset_resolver
{
	inline uintptr_t resolve_schema_system()
	{
		const auto pattern = m_memory->find_pattern(SCHEMASYSTEM_DLL, GET_SCHEMA_SYSTEM);
		if (pattern.has_value())
			return pattern->rip().as<uintptr_t>();

		const auto [schema_base, schema_size] = m_memory->get_module_info(SCHEMASYSTEM_DLL);
		if (!schema_base.has_value() || !schema_size.has_value())
			return 0;

		return *schema_base + cs2_dumper::interfaces::schemasystem_dll::SchemaSystem_001;
	}

	inline std::optional<uintptr_t> client_base()
	{
		const auto [base, size] = m_memory->get_module_info(CLIENT_DLL);
		if (!base.has_value() || !size.has_value())
			return std::nullopt;

		return base;
	}

	template<typename T = uintptr_t>
	T read_client_ptr(const std::ptrdiff_t offset)
	{
		const auto base = client_base();
		if (!base.has_value())
			return static_cast<T>(0);

		return m_memory->read_t<T>(*base + offset);
	}

	inline bool is_plausible_user_ptr(const uintptr_t address)
	{
		// Win64 game modules live in the upper canonical range; reject heap/stack noise.
		return address >= 0x7FF000000000ULL || address < 0x10000;
	}

	inline bool is_plausible_global_vars(uintptr_t address)
	{
		if (!address)
			return false;

		if (address < 0x10000)
			return false;

		// Reject heap pointers mistaken for CGlobalVars during map loads.
		if (address < 0x7FF000000000ULL)
			return false;

		return true;
	}

	inline uintptr_t resolve_global_vars()
	{
		const auto from_offset = read_client_ptr<uintptr_t>(
			cs2_dumper::offsets::client_dll::dwGlobalVars);
		if (is_plausible_global_vars(from_offset))
			return from_offset;

		const auto pattern = m_memory->find_pattern(CLIENT_DLL, GET_GLOBAL_VARS);
		if (pattern.has_value())
		{
			const auto from_pattern = m_memory->read_t<uintptr_t>(
				pattern->rip().as<uintptr_t>());
			if (is_plausible_global_vars(from_pattern))
				return from_pattern;
		}

		return from_offset ? from_offset : 0;
	}

	inline int32_t highest_entity_index()
	{
		if (!i::m_game_entity_system)
			return 1024;

		const auto highest = m_memory->read_t<int32_t>(
			reinterpret_cast<uintptr_t>(i::m_game_entity_system)
			+ cs2_dumper::offsets::client_dll::dwGameEntitySystem_highestEntityIndex);

		if (highest < 0 || highest > 8192)
			return 1024;

		return std::min(highest + 1, 1024);
	}
}