#pragma once
#include <FLHook.h>

namespace Content
{
	void ConnectAPIs();

	typedef bool(__cdecl* _GetMissionProperties)(const uint shipId, st6::vector<uint>& missionProps);
	extern _GetMissionProperties GetMissionProperties;

	typedef bool(__cdecl* _ApplyPilotJob)(const ID_String& jobId, pub::AI::Personality& outPersonality);
	extern _ApplyPilotJob ApplyPilotJob;

	typedef bool(__cdecl* _GetPilotPersonality)(const uint& pilotId, pub::AI::Personality& outPersonality);
	extern _GetPilotPersonality GetPilotPersonality;

	typedef bool(__cdecl* _GetPilotPersonalityWithJob)(const uint& pilotId, const ID_String& jobId, pub::AI::Personality& outPersonality);
	extern _GetPilotPersonalityWithJob GetPilotPersonalityWithJob;
}