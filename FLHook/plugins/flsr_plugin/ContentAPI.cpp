#include "ContentAPI.h"

namespace Content
{
	// Base offset of ContentDLL: 0x6EA0000

	_GetMissionProperties GetMissionProperties;
	_ApplyPilotJob ApplyPilotJob;
	_GetPilotPersonality GetPilotPersonality;
	_GetPilotPersonalityWithJob GetPilotPersonalityWithJob;

	_FindFormation FindFormation;

	_SpacePopAddExclusionSphere SpacePopAddExclusionSphere;
	_SpacePopRemoveExclusionSphere SpacePopRemoveExclusionSphere;

	_FindBaseInfo FindBaseInfo;
	_FindSystemInfo FindSystemInfo;

	_BuildNpcName BuildNpcName;
	_CreateNpcNameReputation CreateNpcNameReputation;
	_CreateMsnNpcReputation CreateMsnNpcReputation;
	_CreateNpcShip CreateNpcShip;
	_CreateNpcShips CreateNpcShips;

	_GetFactionProps GetFactionProps;
	_PickSpaceCostume PickSpaceCostume;
	_PickVoice PickVoice;
	_PickGender PickGender;

	_SupportsRoles SupportsRoles;
	_FindVoiceProperties FindVoiceProperties;

	void ConnectAPIs()
	{
		GetMissionProperties = (_GetMissionProperties)CONTENT_ADDR(0xB87D0);
		ApplyPilotJob = (_ApplyPilotJob)CONTENT_ADDR(0x9DF10);
		GetPilotPersonality = (_GetPilotPersonality)CONTENT_ADDR(0x9E020);
		GetPilotPersonalityWithJob = (_GetPilotPersonalityWithJob)CONTENT_ADDR(0x9DFD0);

		FindFormation = (_FindFormation)CONTENT_ADDR(0x5D1A0);

		SpacePopAddExclusionSphere = (_SpacePopAddExclusionSphere)CONTENT_ADDR(0xBA840);
		SpacePopRemoveExclusionSphere = (_SpacePopRemoveExclusionSphere)CONTENT_ADDR(0xBAAF0);

		FindBaseInfo = (_FindBaseInfo)CONTENT_ADDR(0xC0C0);
		FindSystemInfo = (_FindSystemInfo)CONTENT_ADDR(0xD5F30);

		BuildNpcName = (_BuildNpcName)CONTENT_ADDR(0x919D0);
		CreateNpcNameReputation = (_CreateNpcNameReputation)CONTENT_ADDR(0x91910);
		CreateMsnNpcReputation = (_CreateMsnNpcReputation)CONTENT_ADDR(0x91D40);
		CreateNpcShip = (_CreateNpcShip)CONTENT_ADDR(0xD32E0);
		CreateNpcShips = (_CreateNpcShips)CONTENT_ADDR(0xD3810);

		GetFactionProps = (_GetFactionProps)CONTENT_ADDR(0xB0650);
		PickSpaceCostume = (_PickSpaceCostume)CONTENT_ADDR(0xAF430);
		PickVoice = (_PickVoice)CONTENT_ADDR(0xAF620);
		PickGender = (_PickGender)CONTENT_ADDR(0xAF7C0);

		SupportsRoles = (_SupportsRoles)CONTENT_ADDR(0x106E30);
		FindVoiceProperties = (_FindVoiceProperties)CONTENT_ADDR(0x106E50);
	}
}
