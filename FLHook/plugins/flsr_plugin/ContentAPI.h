#pragma once
#include <FLHook.h>

namespace Content
{
	void ConnectAPIs();

	typedef bool(__cdecl* _GetMissionProperties)(const uint shipId, st6::vector<uint>& missionProps);
	extern _GetMissionProperties GetMissionProperties;
}