#include "ShipSpawning.h"
#include "NpcAppearances.h"
#include "../../ContentAPI.h"
#include "../Plugin.h"
#include <random>

namespace ShipSpawning
{
	struct iShipTable // 1456 bytes
	{
		// This is a table that contains variables when ship was being created "mostly", majority of the stuff is not read after ship is created
		HMODULE ContentConfg;
		uint iShipID;
		void* iRepTab;
		DWORD unk1[72];
		uint* missionProperties;
		void* missionPropertiesEnd;
		DWORD unk7;
		uint archetypeId;
		DWORD unk2[6];
		uint wingId;
		DWORD unk3[25];
		float lifetime;
		DWORD unk4;
		uint loadoutId;
		float currentLifetime;
		DWORD unk5;
		pub::AI::Personality personality; // offset 0x1D0, size 984bytes
		uint unk6[2];
	};

	std::unordered_map<uint, iShipTable*> shipTableByShipId;

	/* End of Venemon's code */

	struct QueuedShipTableEntry
	{
		uint objId = 0;
		uint repId = 0;
		float lifeTime = -1.0f;
		uint wingLeaderObjId = 0;
		std::unordered_set<uint> wingEscortObjIds;
	};

	uint wingId = UINT_MAX;
	std::unordered_map<uint, std::vector<QueuedShipTableEntry>> shipIdsBySystemIdQueueForPopulationManager;

	static QueuedShipTableEntry* FindQueuedShipEntryByShipId(const uint shipId)
	{
		for (auto& systemEntry : shipIdsBySystemIdQueueForPopulationManager)
		{
			for (auto& shipEntry : systemEntry.second)
			{
				if (shipEntry.objId == shipId)
					return &shipEntry;
			}
		}
		return nullptr;
	}

	void AssignToWing(const uint shipId, const uint wingLeaderShipId)
	{
		if (const auto& entry = FindQueuedShipEntryByShipId(shipId); entry)
		{
			entry->wingLeaderObjId = wingLeaderShipId;
			return;
		}

		if (const auto& entry = FindQueuedShipEntryByShipId(wingLeaderShipId); entry)
		{
			entry->wingEscortObjIds.insert(shipId);
			return;
		}

		const auto& foundShipEntry = shipTableByShipId.find(shipId);
		if (foundShipEntry == shipTableByShipId.end())
			return;
	
		const auto& foundLeaderEntry = shipTableByShipId.find(wingLeaderShipId);
		if (foundLeaderEntry == shipTableByShipId.end())
			return;

		foundShipEntry->second->wingId = foundLeaderEntry->second->wingId;
	}

	void UnassignFromWing(const uint shipId)
	{
		const auto& foundShipEntry = shipTableByShipId.find(shipId);
		if (foundShipEntry != shipTableByShipId.end())
		{
			foundShipEntry->second->wingId = wingId--;
			for (auto& systemEntry : shipIdsBySystemIdQueueForPopulationManager)
			{
				for (auto& shipEntry : systemEntry.second)
				{
					if (shipEntry.wingEscortObjIds.contains(shipId))
						shipEntry.wingEscortObjIds.erase(shipId);
				}
			}
		}
		else
		{
			const auto& entry = FindQueuedShipEntryByShipId(shipId);
			if (entry)
				entry->wingLeaderObjId = 0;
		}
	}

	float GetLifeTime(const uint shipId)
	{
		const auto& foundShipEntry = shipTableByShipId.find(shipId);
		if (foundShipEntry != shipTableByShipId.end())
		{
			const float lifeTime = foundShipEntry->second->lifetime;
			return lifeTime <= 0.0f ? lifeTime : lifeTime / 15.0f; // 15 being the max decrement per second
		}
		return -1.0f;
	}

	void SetLifeTime(const uint shipId, const float lifeTime)
	{
		const float newLifeTime = lifeTime < 0.0f ? -1.0f : lifeTime * 15.0f; // 15 being the max decrement per second;
		const auto& foundShipEntry = shipTableByShipId.find(shipId);
		if (foundShipEntry != shipTableByShipId.end())
		{
			foundShipEntry->second->lifetime = newLifeTime;
			foundShipEntry->second->currentLifetime = lifeTime <= 0.0f ? 1.0f : lifeTime * 15.0f;
		}
		else
		{
			const auto& entry = FindQueuedShipEntryByShipId(shipId);
			if (entry)
				entry->lifeTime = lifeTime;
		}
	}

	uint CreateNPC(const NpcCreationParams& params)
	{
		Content::SystemInfo* systemInfo = Content::FindSystemInfo(&params.systemId);
		if (!systemInfo)
		{
			ConPrint(L"ERROR: MSN NPC System " + std::to_wstring(params.systemId) + L" not found.\n");
			return 0;
		}

		uint repGroupId = -1;
		pub::Reputation::GetReputationGroup(repGroupId, params.faction.c_str());
		if (!repGroupId)
		{
			ConPrint(L"ERROR: MSN NPC Faction " + stows(params.faction.c_str()) + L" not found.\n");
			return 0;
		}

		const Content::FactionProps* factionProps = Content::GetFactionProps(repGroupId);
		Content::NpcShipParams npcParams;
		Content::NpcNameParams nameParams;
		npcParams.voiceId = params.voiceId;
		if (!npcParams.voiceId)
		{
			if (Content::PickGender(factionProps, nameParams.gender))
			{
				if (!Content::PickVoice(factionProps, nameParams.gender | Content::VoiceRoles::combat_lev_2, npcParams.voiceId))
				{
					if (nameParams.gender == Content::VoiceRoles::male)
						nameParams.gender = Content::VoiceRoles::female;
					else
						nameParams.gender = Content::VoiceRoles::male;
					if (!Content::PickVoice(factionProps, nameParams.gender | Content::VoiceRoles::combat_lev_2, npcParams.voiceId))
						nameParams.gender = Content::VoiceRoles::undefined;
				}
			}
		}
		else
		{
			const Content::VoiceProperties* voiceProps = Content::FindVoiceProperties(npcParams.voiceId);
			if (voiceProps)
			{
				if (Content::SupportsRoles(voiceProps, Content::VoiceRoles::male))
					nameParams.gender = Content::VoiceRoles::male;
				else if (Content::SupportsRoles(voiceProps, Content::VoiceRoles::female))
				    nameParams.gender = Content::VoiceRoles::female;
			}
		}

		if (params.idsName || params.shipNameDisplayed)
		{
			Content::MsnNpc contentMsnNpc;
			contentMsnNpc.repGroupId = repGroupId;
			if (params.shipNameDisplayed)
				pub::GetShipArchSTRID(params.archetypeId, contentMsnNpc.individualName);
			else
				contentMsnNpc.individualName = params.idsName;
			Content::CreateMsnNpcReputation(contentMsnNpc, &npcParams.reputation);
		}
		else
		{
			if (npcParams.voiceId && nameParams.gender)
			{
				Content::NpcNameRequest nameRequest;
				nameRequest.nameIndex = 0; // Ensures we get a plain FirstName + LastName.
				if (Content::BuildNpcName(repGroupId, nameRequest, nameParams, false))
					Content::CreateNpcNameReputation(nameParams, &npcParams.reputation);
			}
		}

		if (!npcParams.reputation)
		{
			Content::MsnNpc contentMsnNpc;
			contentMsnNpc.repGroupId = repGroupId;
			pub::GetShipArchSTRID(params.archetypeId, contentMsnNpc.individualName);
			if (!Content::CreateMsnNpcReputation(contentMsnNpc, &npcParams.reputation))
				return 0;
		}

		npcParams.nickname.len = std::snprintf(npcParams.nickname.data, sizeof(npcParams.nickname.data), "flsr_msn_%u_npc_%u", params.missionId, params.msnNpcId);
		Content::GetMissionProperties(npcParams.shipArchId, npcParams.npcClassIdsAndShipMissionPropertyIds);
		npcParams.npcClassIdsAndShipMissionPropertyIds.push_back(CreateID("lawful"));
		npcParams.npcClassIdsAndShipMissionPropertyIds.push_back(CreateID("FIGHTER"));
		npcParams.msnLabels.clear();
		npcParams.controllerId = params.controllerId;
		npcParams.arrivalObjId = params.launchObjId;
		if (npcParams.arrivalObjId)
		{
			IObjRW* inspect;
			StarSystem* system;
			if (GetShipInspect(npcParams.arrivalObjId, inspect, system) && (inspect->cobj->objectClass | CObject::CSOLAR_OBJECT))
			{
				const uint baseId = reinterpret_cast<CSolar*>(inspect->cobj)->baseId;
				if (baseId)
					npcParams.base = Content::FindBaseInfo(&baseId);
			}
		}
		npcParams.system = systemInfo;
		npcParams.hitPoints = params.hitpoints;
		npcParams.shipArchId = params.archetypeId;
		npcParams.loadoutId = params.loadoutId;
		npcParams.cargo.clear();
		npcParams.orientation = params.orientation;
		npcParams.position = params.position;
		if (params.costume.head || params.costume.body)
			npcParams.commCostume = params.costume;
		else if (nameParams.gender != Content::VoiceRoles::undefined)
			Content::PickSpaceCostume(factionProps, nameParams.gender, npcParams.commCostume);
		npcParams.creationType = 0;
		npcParams.directives.items.clear();
		npcParams.stateGraphId = pub::StateGraph::get_state_graph(params.stateGraphName.c_str(), pub::StateGraph::TYPE_LEADER);;
		npcParams.pilot.id = params.pilotId;
		if (params.pilotJobId)
			Content::GetPilotPersonalityWithJob(params.pilotId, ID_String(params.pilotJobId), npcParams.personality);
		else
			Content::GetPilotPersonality(params.pilotId, npcParams.personality);
		npcParams.level = params.level;

		Content::NpcShip* createdShip = nullptr;
		if (Content::CreateNpcShip(systemInfo, npcParams, npcParams.arrivalObjId, &createdShip) != 0)
			return 0; // Needs to be handled in the future! Deferred spawns!
		return createdShip->spaceObjId;
	}
}