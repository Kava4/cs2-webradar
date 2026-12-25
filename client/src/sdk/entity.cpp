#include "pch.hpp"

const c_base_handle c_entity_instance::get_ref_e_handle()
{
	const uintptr_t entity = reinterpret_cast<uintptr_t>(m_pEntity());
	if (!entity)
		return c_base_handle();

	const auto entry_idx = m_memory->read_t<int32_t>(entity + 0x10);
	const auto serial_num = m_memory->read_t<int32_t>(entity + 0x14);
	const auto flags = m_memory->read_t<int32_t>(entity + 0x20);

	return c_base_handle(entry_idx, serial_num - (flags & 1));
}

const std::string c_entity_instance::get_schema_class_name()
{
	const uintptr_t identity = reinterpret_cast<uintptr_t>(m_pEntity());
	if (!identity)
		return {};

	// CEntityIdentity: m_pClassInfo @ 0x08 (NOT 0x10 — that is m_Idx).
	const auto class_info = m_memory->read_t<uintptr_t>(identity + 0x08);
	if (!class_info)
		return {};

	const auto unk1 = m_memory->read_t<uintptr_t>(class_info + 0x50);
	if (!unk1)
		return {};

	const auto name_ptr = m_memory->read_t<uintptr_t>(unk1 + 0x08);
	if (!name_ptr)
		return {};

	std::string name = m_memory->read_t<std::string>(name_ptr);
	return name;
}

const std::string c_cs_player_pawn::get_model_name()
{
	uintptr_t scene_node = reinterpret_cast<uintptr_t>(m_pGameSceneNode());
	if (!scene_node)
		return {};

	uintptr_t model_state = scene_node + 0x160;
	const auto model_name_ptr = m_memory->read_t<uintptr_t>(model_state + 0x8);
	if (!model_name_ptr)
		return {};

	std::string model_path = m_memory->read_t<std::string>(model_name_ptr);
	if (model_path.empty())
		return {};

	size_t last_slash = model_path.rfind("/");
	size_t last_dot = model_path.rfind(".");
	if (last_slash == std::string::npos || last_dot == std::string::npos)
		return model_path;

	return model_path.substr(last_slash + 1, last_dot - last_slash - 1);
}

c_cs_player_controller* c_cs_player_controller::get_local_player_controller()
{
	auto controller = offset_resolver::read_client_ptr<c_cs_player_controller*>(
		cs2_dumper::offsets::client_dll::dwLocalPlayerController);

	if (!controller)
	{
		const auto pattern = m_memory->find_pattern(CLIENT_DLL, GET_LOCAL_PLAYER_CONTROLLER);
		if (pattern.has_value())
			controller = m_memory->read_t<c_cs_player_controller*>(pattern->rip().as<uintptr_t>());
	}

	return controller;
}

c_cs_player_pawn* c_cs_player_controller::get_player_pawn()
{
	c_base_handle handle = m_hPawn();
	if (!handle.is_valid())
		return nullptr;

	return i::m_game_entity_system->get<c_cs_player_pawn*>(handle);
}

const e_colors c_cs_player_controller::get_color()
{
	int32_t color = static_cast<int32_t>(m_iCompTeammateColor());
	if (color == -1)
		return e_colors::white;

	return static_cast<e_colors>(color);
}

const f_vector& c_cs_player_controller::get_vec_origin()
{
	static f_vector s_zero{};
	auto pawn = get_player_pawn();
	if (!pawn)
		return s_zero;

	return pawn->get_scene_origin();
}

const f_vector& c_base_entity::get_scene_origin()
{
	static f_vector s_origin{};
	auto* game_scene_node = m_pGameSceneNode();
	if (!game_scene_node)
	{
		s_origin = f_vector{};
		return s_origin;
	}

	// Schema: CGameSceneNode->m_vecAbsOrigin (0xC8) — do not hardcode 0xD0.
	s_origin = game_scene_node->m_vecAbsOrigin();
	return s_origin;
}

c_base_player_weapon* c_base_player_weapon::get(const int32_t idx)
{
	c_base_handle handle = m_memory->read_t<c_base_handle>(reinterpret_cast<uintptr_t>(this) + idx * sizeof(c_base_handle));
	if (!handle.is_valid())
		return nullptr;

	return i::m_game_entity_system->get<c_base_player_weapon*>(handle);
}
