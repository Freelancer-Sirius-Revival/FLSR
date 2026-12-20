#include "../Mark.h"
#include "Mission.h"
#include "MissionBoard.h"
#include "ClientObjectives.h"
#include "conditions/CndCommComplete.h"
#include "conditions/CndCount.h"
#include "conditions/CndLeaveMsn.h"
#include "objectives/ObjDock.h"
#include "ShipSpawning.h"
#include "LifeTimes.h"
#include "../Plugin.h"

namespace Missions
{
	//std::unordered_map<uint, Mission*> missionsByControllerId;
	std::unordered_map<uint, Mission> missions;

	//struct MissionCreationData
	//{
	//	std::string name = "";
	//	bool initiallyActive = false;
	//	bool manuallyCrafted = false;
	//};

	IDLL* MissionControllerFactory(const uint controllerId, const void* data)
	{
		auto mission = (Mission*)data;
		mission->controllerId = controllerId;
		return mission;
	}

	static void ClearMusic(const uint clientId)
	{
		pub::Audio::Tryptich music;
		music.spaceMusic = 0;
		music.dangerMusic = 0;
		music.battleMusic = 0;
		music.overrideMusic = 0;
		music.playOnce = false;
		music.crossFadeDurationInS = 4.0f;
		pub::Audio::SetMusic(clientId, music);
	}

	Mission::Mission(const std::string name, const uint id, const bool initiallyActive, const bool manuallyCrafted) :
		name(name),
		controllerId(0),
		id(id),
		initiallyActive(initiallyActive),
		manuallyCrafted(manuallyCrafted),
		state(initiallyActive ? MissionState::AwaitingInitialActivation : MissionState::Inactive),
		offerId(0),
		missionResult(MissionResult::Success),
		reofferRemainingTime(0.0f)
	{
		const std::string factoryName = "MSN:" + name;
		RegisterFLSRControllerFactory(factoryName, &MissionControllerFactory);
		// This assigns the controller ID
		pub::Controller::Create("../../EXE/flhook_plugins/flsr.dll", factoryName.c_str(), (pub::Controller::CreateParms*)this, pub::Controller::PRIORITY::NORMAL);
		//missionsByControllerId.insert({ controllerId, this });
	}

	Mission::~Mission()
	{
		// Destroy all triggers first. This is to unregister all conditions before destroying any left-overs of this mission.
		triggers.clear();
		End();
		pub::Controller::Destroy(controllerId);
		//missionsByControllerId.erase(controllerId);
	}

	void Mission::HandleMessage(const pub::Controller::EMessage message, void* const data)
	{

	}

	void Mission::End()
	{
		state = MissionState::Finished;

		std::queue<std::pair<uint, MissionObject>> emptyQueue;
		std::swap(triggerExecutionQueue, emptyQueue);

		for (auto& trigger : triggers)
			trigger.second.Deactivate();

		dynamicConditions.clear();
		objectiveConditionByObjectId.clear();

		for (const uint clientId : clientIds)
		{
			ClearMusic(clientId);

			if (const auto& markEntry = markedObjIdsByClientId.find(clientId); markEntry != markedObjIdsByClientId.end())
			{
				for (const uint objId : markEntry->second)
					Mark::Unmark(markEntry->first, objId);
			}

			uint msnId;
			pub::Player::GetMsnID(clientId, msnId);
			if (msnId == offerId)
				pub::Player::SetMsnID(clientId, 0, 0, false, 0);
			ClientObjectives::ClearClientObjectives(clientId, id);
		}

		// Destroy all spawned objects of this mission.
		for (auto it = objectIds.begin(); it != objectIds.end();)
		{
			const auto objectId = *it;
			it = objectIds.erase(it);
			if (pub::SpaceObj::ExistsAndAlive(objectId) == 0 && !(ShipSpawning::GetLifeTime(objectId) > 0.0f || GetSolarLifeTime(objectId) > 0.0f))
				pub::SpaceObj::Destroy(objectId, DestroyType::VANISH);
		}

		objectIdsByName.clear();
		objectsByLabel.clear();
		objectIds.clear();
		clientIds.clear();
		markedObjIdsByClientId.clear();
		ongoingComms.clear();

		if (offerId)
			MissionBoard::DeleteOffer(offerId);

		offerId = 0;

		if (offer.reofferCondition == MissionReofferCondition::Always ||
			(offer.reofferCondition == MissionReofferCondition::OnFail && missionResult == Mission::MissionResult::Failure) ||
			(offer.reofferCondition == MissionReofferCondition::OnSuccess && missionResult == Mission::MissionResult::Success))
		{
			state = MissionState::Inactive;
			reofferRemainingTime = offer.reofferDelay;
		}

		if (manuallyCrafted)
			state = MissionState::Inactive;
	}

	void Mission::Start()
	{
		if (!CanBeStarted())
			return;

		reofferRemainingTime = 0.0f;
		missionResult = MissionResult::Success;
		state = MissionState::Active;

		// First reset all triggers
		for (auto& trigger : triggers)
			trigger.second.Reset();

		// Only now execute those that should be initially active. With e.g. Cnd_True they might instantly activate other triggers while we are still looping here.
		std::vector<Trigger*> sortedTriggers(triggers.size());
		for (auto& trigger : triggers)
			sortedTriggers[trigger.second.sortPosition] = &trigger.second;
		
		for (auto& trigger : sortedTriggers)
		{
			if (trigger->IsAwaitingInitialActivation())
				trigger->Activate();
		}
	}

	bool Mission::CanBeStarted() const
	{
		return state == MissionState::AwaitingInitialActivation || state == MissionState::Inactive;
	}

	bool Mission::IsActive() const
	{
		return state == MissionState::Active;
	}

	bool Mission::IsFinished() const
	{
		return state == MissionState::Finished;
	}

	void Mission::QueueTriggerExecution(const uint triggerId, const MissionObject& activator)
	{
		const bool queueWasEmpty = triggerExecutionQueue.empty();
		triggerExecutionQueue.push({ triggerId, activator });

		// If the queue was empty, start processing. Otherwise assume this queue is being processed.
		if (!queueWasEmpty)
			return;

		while (!triggerExecutionQueue.empty())
		{
			const auto& entry = triggerExecutionQueue.front();
			Trigger& trigger = triggers.at(entry.first);
			trigger.Execute(entry.second); // This may also end the mission. In that case the execution queue is being emptied.
			if (!triggerExecutionQueue.empty())
				triggerExecutionQueue.pop();
		}
	}

	void Mission::EvaluateCountConditions(const uint label) const
	{
		Hooks::CndCount::EvaluateCountConditions(id, objectsByLabel, label);
	}

	void Mission::AddObject(const uint objId, const uint name, const std::unordered_set<uint> labels)
	{
		objectIds.insert(objId);
		objectIdsByName[name] = objId;
		for (const auto& label : labels)
		{
			objectsByLabel[label].emplace_back(MissionObjectType::Object, objId);
			EvaluateCountConditions(label);
		}
	}

	void Mission::AddLabelToObject(const MissionObject& object, const uint label)
	{
		if (object.id == 0)
			return;

		if (object.type == MissionObjectType::Client && !clientIds.contains(object.id))
		{
			if (!HkIsValidClientID(object.id) || HkIsInCharSelectMenu(object.id))
				return;

			if (offerId)
				pub::Player::SetMsnID(object.id, offerId, object.id, false, 0);

			clientIds.insert(object.id);
		}

		for (const auto& objectByLabel : objectsByLabel[label])
		{
			if (objectByLabel == object)
				return;
		}

		objectsByLabel[label].push_back(object);
		EvaluateCountConditions(label);
	}

	void Mission::RemoveLabelFromObject(const MissionObject& object, const uint label)
	{
		if (object.id == 0)
			return;

		if (const auto& objectByLabel = objectsByLabel.find(label); objectByLabel != objectsByLabel.end())
		{
			for (auto it = objectByLabel->second.begin(); it != objectByLabel->second.end();)
			{
				if (*it == object)
					it = objectByLabel->second.erase(it);
				else
					it++;
			}
			if (objectByLabel->second.empty())
				objectsByLabel.erase(label);
		}

		EvaluateCountConditions(label);

		// Once all labels were removed from a client, delete it from the mission.
		if (object.type == MissionObjectType::Client)
		{
			for (const auto& objectByLabel : objectsByLabel)
			{
				for (const auto& foundObject : objectByLabel.second)
				{
					if (foundObject == object)
						return;
				}
			}
			RemoveClient(object.id);
		}
	}

	void Mission::DeleteTriggerBranch(const MissionObject& activator)
	{
		for (auto it = triggers.begin(); it != triggers.end();)
		{
			if (it->second.IsBranchFor(activator))
				it = triggers.erase(it);
			else
				it++;
		}
	}

	void Mission::RemoveObject(const uint objId)
	{
		if (!objectIds.contains(objId))
			return;

		DeleteTriggerBranch(MissionObject(MissionObjectType::Object, objId));

		for (auto it = objectIdsByName.begin(); it != objectIdsByName.end();)
		{
			if (it->second == objId)
				it = objectIdsByName.erase(it);
			else
				it++;
		}
		std::vector<uint> labels;
		for (auto labelsIt = objectsByLabel.begin(); labelsIt != objectsByLabel.end();)
		{
			for (auto objsIt = labelsIt->second.begin(); objsIt != labelsIt->second.end();)
			{
				if (objsIt->type == MissionObjectType::Object && objsIt->id == objId)
				{
					labels.push_back(labelsIt->first);
					objsIt = labelsIt->second.erase(objsIt);
				}
				else
					objsIt++;
			}
			if (labelsIt->second.empty())
				labelsIt = objectsByLabel.erase(labelsIt);
			else
				labelsIt++;
		}
		objectIds.erase(objId);
		objectiveConditionByObjectId.erase(objId);

		for (const auto& label : labels)
			EvaluateCountConditions(label);
	}

	void Mission::RemoveClient(const uint clientId)
	{
		if (!clientIds.contains(clientId))
			return;

		DeleteTriggerBranch(MissionObject(MissionObjectType::Client, clientId));

		Hooks::CndLeaveMsn::EvaluateLeaveMission(id, clientId);

		uint msnId;
		pub::Player::GetMsnID(clientId, msnId);
		if (msnId == offerId)
			pub::Player::SetMsnID(clientId, 0, 0, false, 0);
		ClientObjectives::ClearClientObjectives(clientId, id);

		ClearMusic(clientId);
		std::vector<uint> labels;
		for (auto labelsIt = objectsByLabel.begin(); labelsIt != objectsByLabel.end();)
		{
			for (auto objsIt = labelsIt->second.begin(); objsIt != labelsIt->second.end();)
			{
				if (objsIt->type == MissionObjectType::Client && objsIt->id == clientId)
				{
					labels.push_back(labelsIt->first);
					objsIt = labelsIt->second.erase(objsIt);
				}
				else
					objsIt++;
			}
			if (labelsIt->second.empty())
				labelsIt = objectsByLabel.erase(labelsIt);
			else
				labelsIt++;
		}
		
		if (const auto& markEntry = markedObjIdsByClientId.find(clientId); markEntry != markedObjIdsByClientId.end())
		{
			for (const uint objId : markEntry->second)
				Mark::Unmark(markEntry->first, objId);
		}
		markedObjIdsByClientId.erase(clientId);
		lockedDocksByClientId.erase(clientId);
		lastOpenedPopUpNameByClientId.erase(clientId);
		clientIds.erase(clientId);

		for (const auto& label : labels)
			EvaluateCountConditions(label);
	}

	uint Mission::FindObjNameByObjId(const uint objId) const
	{
		for (const auto& entry : objectIdsByName)
		{
			if (entry.second == objId)
				return entry.first;
		}
		return 0;
	}

	bool Mission::TryAddToJobBoard(const uint clientId)
	{
		if (offer.type == pub::GF::MissionType::Unknown ||
			(!clientId && offer.baseIds.empty()) ||
			!CanBeStarted() ||
			reofferRemainingTime > 0.0f ||
			offerId != 0)
		{
			return false;
		}

		reofferRemainingTime = 0.0f;
		MissionBoard::Offer boardOffer;
		boardOffer.type = offer.type;
		boardOffer.system = offer.system;
		boardOffer.group = offer.group;
		boardOffer.title = offer.title;
		boardOffer.description = offer.description;
		boardOffer.reward = offer.reward;
		boardOffer.allowedShipArchetypeIds = offer.shipArchetypeIds;
		if (clientId)
			offerId = MissionBoard::AddPrivateOffer(boardOffer, clientId);
		else
			offerId = MissionBoard::AddPublicOffer(boardOffer, offer.baseIds);

		return true;
	}

	namespace Hooks
	{
		namespace Mission
		{
			float elapsedTimeInSec = 0.0f;
			void __stdcall Elapse_Time_AFTER(float seconds)
			{
				elapsedTimeInSec += seconds;
				if (elapsedTimeInSec < 1.0f)
				{
					returncode = DEFAULT_RETURNCODE;
					return;
				}

				const mstime thresholdTime = timeInMS() - 10000;
				std::unordered_set<uint> missionIdsToDelete;
				for (auto& missionEntry : missions)
				{
					auto& mission = missionEntry.second;

					if (mission.IsFinished())
					{
						missionIdsToDelete.insert(mission.id);
						continue;
					}

					/* Reoffering missions to job board */
					mission.reofferRemainingTime = std::max<float>(0.0f, mission.reofferRemainingTime - elapsedTimeInSec);
					mission.TryAddToJobBoard(0);

					/* Comms timeouts */
					std::vector<std::pair<uint, Missions::Mission::CommEntry>> entriesToRemove;
					entriesToRemove.reserve(mission.ongoingComms.size());
					for (const auto& comm : mission.ongoingComms)
					{
						if (comm.second.sendTime < thresholdTime)
							entriesToRemove.push_back(comm);
					}

					for (const auto& entry : entriesToRemove)
					{
						Hooks::CndCommComplete::CommComplete(0, *entry.second.receiverObjIds.begin(), entry.second.voiceLineId, (Hooks::CndCommComplete::CommResult)0);
						if (mission.ongoingComms.contains(entry.first))
							mission.ongoingComms.erase(entry.first);
						// else: The CndCommComplete has erased the comm-entry itself.
					}
				}

				for (const uint missionId : missionIdsToDelete)
				{
					const auto& mission = missions.at(missionId);
					MissionBoard::DeleteOffer(mission.offerId);
					missions.erase(missionId);
				}

				elapsedTimeInSec = 0.0f;
				returncode = DEFAULT_RETURNCODE;
			}

			static void OrderBreakFormation(const uint objId)
			{
				pub::AI::SetPersonalityParams personality;
				pub::AI::get_personality(objId, personality.personality);
				const uint graphId = pub::AI::get_state_graph_id(objId);
				personality.state_graph = pub::StateGraph::get_state_graph(graphId, pub::StateGraph::TYPE_LEADER);
				personality.state_id = true;
				personality.contentCallback = 0;
				personality.directiveCallback = 0;
				pub::AI::SubmitState(objId, &personality);

				pub::AI::update_formation_state(objId, objId, { 0, 0, 0 });
				ShipSpawning::UnassignFromWing(objId);
			}

			const uint NNAccessDeniedId = CreateID("info_access_denied");

			int __cdecl Dock_Call(unsigned int const& shipId, unsigned int const& dockTargetId, int dockPortIndex, enum DOCK_HOST_RESPONSE response)
			{
				if (response == DOCK_HOST_RESPONSE::ACCESS_DENIED || response == DOCK_HOST_RESPONSE::DOCK_DENIED)
				{
					returncode = DEFAULT_RETURNCODE;
					return 0;
				}

				// Check whether the player is actually allowed to dock to these places.
				const uint clientId = HkGetClientIDByShip(shipId);
				if (clientId)
				{
					for (const auto& missionEntry : missions)
					{
						if (const auto& lockedDockEntry = missionEntry.second.lockedDocksByClientId.find(clientId); lockedDockEntry != missionEntry.second.lockedDocksByClientId.end())
						{
							// Static world dock targets
							if (lockedDockEntry->second.contains(dockTargetId))
							{
								pub::Player::SendNNMessage(clientId, NNAccessDeniedId);
								returncode = NOFUNCTIONCALL;
								return 0;
							}
							// Mission dock target
							else if (const auto& objEntry = missionEntry.second.objectIdsByName.find(dockTargetId); objEntry != missionEntry.second.objectIdsByName.end())
							{
								pub::Player::SendNNMessage(clientId, NNAccessDeniedId);
								returncode = NOFUNCTIONCALL;
								return 0;
							}
						}
					}

					returncode = DEFAULT_RETURNCODE;
					return 0;
				}

				// In this loop all NPCs of a formation will be removed from the formation if they are docking somewhere.
				for (auto& missionEntry : missions)
				{
					auto& mission = missionEntry.second;
					if (mission.objectIds.contains(shipId))
					{
						IObjRW* inspect;
						StarSystem* system;
						if (!GetShipInspect(shipId, inspect, system))
						{
							returncode = DEFAULT_RETURNCODE;
							return 0;
						}
						IObjRW* formationLeader;
						inspect->get_formation_leader(formationLeader);
						if (formationLeader == inspect)
						{
							auto followers = std::vector<IObjRW*>(inspect->get_formation_follower_count());
							inspect->get_formation_followers(followers.data(), followers.size());
							for (uint index = 0, length = followers.size(); index < length; index++)
							{
								const uint followerObjId = followers[index]->get_id();
								pub::AI::DirectiveCancelOp cancelOp;
								pub::AI::SubmitDirective(followerObjId, &cancelOp);
								OrderBreakFormation(followerObjId);
								ObjDock(ObjectiveParent(mission.id, 0), dockTargetId).Execute(ObjectiveState(followerObjId, 0, true));
							}
						}
						OrderBreakFormation(shipId);
					}
				}

				returncode = DEFAULT_RETURNCODE;
				return 0;
			}

			void __stdcall Send_FLPACKET_COMMON_POP_UP_DIALOG(uint clientId, FmtStr* heading, FmtStr* text, uint buttons)
			{
				// Always clear the popup id of a client once a packet was sent from any origin (e.g. another plugin/piece of code).
				// The popup id for this client must be set manually directly by the responsible feature after this packet was sent.
				for (auto& missionEntry : missions)
					missionEntry.second.lastOpenedPopUpNameByClientId.erase(clientId);
				returncode = DEFAULT_RETURNCODE;
			}
		}
	}
}