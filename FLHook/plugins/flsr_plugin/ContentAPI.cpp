#include "ContentAPI.h"

namespace Content
{
	// Base offset of ContentDLL: 0x6EA0000

	_GetMissionProperties GetMissionProperties;

	void ConnectAPIs()
	{
		GetMissionProperties = (_GetMissionProperties)CONTENT_ADDR(0xB87D0);
	}
}
