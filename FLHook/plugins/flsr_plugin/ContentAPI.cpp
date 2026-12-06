#include "ContentAPI.h"

namespace Content
{
	// Base offset of ContentDLL: 0x6EA0000

	_GetMissionProperties GetMissionProperties;
	_ApplyPilotJob ApplyPilotJob;
	_GetPilotPersonality GetPilotPersonality;
	_GetPilotPersonalityWithJob GetPilotPersonalityWithJob;
	_FindFormation FindFormation;

	void ConnectAPIs()
	{
		GetMissionProperties = (_GetMissionProperties)CONTENT_ADDR(0xB87D0);
		ApplyPilotJob = (_ApplyPilotJob)CONTENT_ADDR(0x9DF10);
		GetPilotPersonality = (_GetPilotPersonality)CONTENT_ADDR(0x9E020);
		GetPilotPersonalityWithJob = (_GetPilotPersonalityWithJob)CONTENT_ADDR(0x9DFD0);
		FindFormation = (_FindFormation)CONTENT_ADDR(0x5D1A0);
	}
}
