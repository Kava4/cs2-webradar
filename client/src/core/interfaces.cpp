#include "pch.hpp"

bool i::setup()
{
	const auto client_base = offset_resolver::client_base();
	if (!client_base.has_value())
	{
		LOG_ERROR("i::setup failed: client.dll base not resolved");
		return false;
	}

	LOG_INFO("client.dll base=0x%llX", static_cast<unsigned long long>(*client_base));

	m_schema_system = reinterpret_cast<c_schema_system*>(offset_resolver::resolve_schema_system());
	m_global_vars = reinterpret_cast<c_global_vars*>(offset_resolver::resolve_global_vars());
	m_game_entity_system = reinterpret_cast<c_game_entity_system*>(offset_resolver::read_client_ptr<uintptr_t>(
		cs2_dumper::offsets::client_dll::dwGameEntitySystem));

	LOG_INFO("interfaces: schema=%p global_vars=%p entity_system=%p",
		m_schema_system, m_global_vars, m_game_entity_system);

	if (!m_schema_system || !m_global_vars || !m_game_entity_system)
	{
		LOG_ERROR("i::setup failed: one or more interface pointers are null (read path / offsets)");
		return false;
	}

	return true;
}
