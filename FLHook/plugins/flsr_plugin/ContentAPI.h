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

	struct FormationSlot
	{
		Vector position;
		Matrix orientation;
		bool playerSlot;
	};

	struct Formation
	{
		ID_String nickname;
		Vector position;
		Matrix orientation;
		st6::vector<FormationSlot> slots;
	};

	typedef Formation*(__cdecl* _FindFormation)(const uint& formationId);
	extern _FindFormation FindFormation;

	typedef void(__cdecl* _SpacePopAddExclusionSphere)(const float x, const float y, const float z, const float radius);
	extern _SpacePopAddExclusionSphere SpacePopAddExclusionSphere;

	typedef void(__cdecl* _SpacePopRemoveExclusionSphere)(const float x, const float y, const float z, const float radius);
	extern _SpacePopRemoveExclusionSphere SpacePopRemoveExclusionSphere;

	class MissionDirectiveList
	{
	public:
		st6::list<void*> items;
	};

	class NpcReputation;

	struct BaseInfo : public CommReferrable
	{
		uint baseId;
	};

	struct SystemInfo : public CommReferrable
	{
		uint systemId;
		int loadCount = 0;
	};

	struct SpaceObjParams
	{
		NpcReputation* reputation = nullptr;
		void* base = nullptr;
		TString<48> nickname;
		SystemInfo* system = nullptr;
		int hitPoints = -1;
	};

	struct ShipParams : public SpaceObjParams
	{
		Formation* formation = nullptr;
		uint formationSlot = -1;
		uint formationId = -1;
		st6::vector<uint> npcClassIdsAndShipMissionPropertyIds;
		MissionDirectiveList directives;
		uint controllerId = 0; // Mission ID
		int priority = 0; // Always set to zero on NPC creation
		uint shipArchId = 0;
	};

	struct NpcShipParams : public ShipParams
	{
		uchar Field_0x78 = 0; // != 0 makes it ignore NPC being Counted for being Near. Still "in dock, not yet docked out"?
		uint loadoutId = 0;
		st6::vector<pub::SpaceObj::CargoDesc> cargo;
		Matrix orientation;
		Vector position;
		int stateGraphId = -1; // "NOTHING"
		Costume commCostume;
		uint voiceId = 0;
		// +0xfc: one reference held by the block in a member handle (the copy AddRefs it through
		// FUN_06f21fd0, FUN_06ef4bb0 / the unwind maps Release it through FUN_06f28e10). Any guide
		// description: an FGuideDesc from the encounter / random mission code, or a [MetaBehavior]
		// object from the mission ship spawn (TU38 06f167ad-06f167e0); the ship ctor hands it to
		// CreateGuide.
		void* behaviourDesc = nullptr;
		ID_String pilot;
		float originalLifeTime = -1.0f;
		float currentLifeTime = 24.0f;
		float unused = 500.0f; // Transferred to actual NPC Ship but then never read.
		uint arrivalObjId = -1;
		// +0x114: an object id; when set, the guide starts only if the object's type has a bit
		// of 0xc40 (06f33bea-06f33c13).
		uint behaviourTargetId = 0; // e.g. DockTargtId depending on the Behaviour
		st6::list<uint> msnLabels; // just used for scripted missions
		pub::AI::Personality personality;
		uint creationType = 2; // 0 for MsnNPCs, 1 for RMsnNPCs, 2 for ZoneNPCs (default), 3 UNKNOWN (Player?)
		int level = 0;
	};

	struct MsnNpc
	{
		uint repGroupId;
		uint individualName;
		ID_String msnNpcShipArchId;
		ID_String unused = { 0 };
		Costume commCostume;
		uint voiceId;
		ID_String nickname;
	};

	struct NpcNameRequest
	{
		int nameIndex = 0; // only displays a Pilot Name with 0, otherwise creates full name with Formation etc in mind.
		int desig = 0;
		int desigNumber = 0;
		int formationSize = 0;
		int formationSlot = 0;
		uchar unused = 0;
		int level = 0;
		uint shipArchId = 0;
	};

	enum VoiceRoles : uint
	{
		undefined = 0x0,
		male = 0x1,
		female = 0x2,
		combat_lev_1 = 0x4000,
		combat_lev_2 = 0x4,
		combat_lev_3 = 0xc000 | combat_lev_2,
		scan = 0x8,
		hail_hailee = 0x10,
		hail_dock = 0x20,
		dockrequest_dock = 0x40,
		dockrequest_docker = 0x80,
		behavior = 0x100,
		misc_chatter = 0x200,
		fidget = 0x400,
		combat_dock = 0x800,
		random_mission_ship = 0x1000,
		mission_commission = 0x2000
	};

	struct NpcNameParams
	{
		FmtStr first = FmtStr(0,0);
		FmtStr second = FmtStr(0, 0);
		VoiceRoles gender = VoiceRoles::undefined;
		uint repGroupId = -1;
	};

	typedef bool(__cdecl* _BuildNpcName)(const uint repGroupId, const NpcNameRequest& request, NpcNameParams& out, const bool namedLeader);
	extern _BuildNpcName BuildNpcName;

	typedef bool(__cdecl* _CreateNpcNameReputation)(const NpcNameParams& params, NpcReputation** createdReputation);
	extern _CreateNpcNameReputation CreateNpcNameReputation;

	typedef bool(__cdecl* _CreateMsnNpcReputation)(const MsnNpc& npc, NpcReputation** createdReputation);
	extern _CreateMsnNpcReputation CreateMsnNpcReputation;

	typedef BaseInfo* (__cdecl* _FindBaseInfo)(const uint* baseId);
	extern _FindBaseInfo FindBaseInfo;

	typedef SystemInfo*(__cdecl* _FindSystemInfo)(const uint* systemId);
	extern _FindSystemInfo FindSystemInfo;

	class SpaceObj
	{
	public:
		struct Attacker
		{
			uint attackerId;
			float hostility; // hostility, +RelativeDamage * 50 per hit and +10 when more than a second passed since HostilityTime.
			float firstTime;
			float lastTime;
			float hostilityTime;
			bool bWarned;
			bool bProvoked;
		};

		struct PendingComm
		{
			uint previousLineId;
			uint currentLineId;
			uint targetObjId;
			uint unknown;
		};

		uint spaceObjId;
		void* reputation;
		void* base;
		SystemInfo* system;
		Attacker attackers[8];
		TString<48> nickname;
		st6::vector<PendingComm> pendingComms;
		uint padding;
	};

	class ShipBase : public SpaceObj, public pub::AI::DirectiveCallback
	{
	public:
		uchar bInCombat = 0;
		uchar bScanTarget = 0;
		uint tradeLaneEntryRing = 0;
		uint tradeLaneEndRing = 0;
		st6::vector<uint> classIds;
		uint shipArchId;
		st6::vector<std::pair<uint, float>> damage;
		uint formationSlot;
		Formation* formation;
		uint formationId;
		MissionDirectiveList directives;
		st6::list<void*>::iterator currentDirective;
		int priority;
		void* activeDirective = nullptr;
		uint controllerId;
	};

	class NpcShip : public ShipBase, public pub::AI::ContentCallback
	{
	public:
		void* guide;
		st6::list<uint> msnLabels;
		int fleeState = 0;
		float fleeDistance = 0.0f;
		Vector fleePosition;
		uint fleeObjectId = 0;
		void* lastHailPlayer = nullptr;
		double lastHailTime = -1.0;
		bool Field_0x1b1 = false;
		uint creationKind;
		int commLinesLeft = 5;
		float originalLifeTime;
		float unused;
		uint loadoutId;
		float currentLifeTime;
		ID_String pilotId;
		pub::AI::Personality personality;
		uchar Field_0x5a8;
		ID_String encounterParamsId;
	};

	typedef int(__thiscall* _CreateNpcShip)(const SystemInfo* system, const NpcShipParams& params, const uint dockTarget, NpcShip** createdShip);
	extern _CreateNpcShip CreateNpcShip;

	typedef int(__thiscall* _CreateNpcShips)(const SystemInfo* system, const st6::list<NpcShipParams>& paramsList, const uint dockTarget, st6::list<NpcShip*>* createdShips);
	extern _CreateNpcShips CreateNpcShips;

	class FactionProps;

	typedef FactionProps*(__cdecl* _GetFactionProps)(const uint& groupId);
	extern _GetFactionProps GetFactionProps;

	typedef bool(__thiscall* _PickSpaceCostume)(const FactionProps* factionProps, const VoiceRoles gender, Costume& pickedCostume);
	extern _PickSpaceCostume PickSpaceCostume;

	typedef bool(__thiscall* _PickVoice)(const FactionProps* factionProps, const uint roles, uint& pickedVoiceId);
	extern _PickVoice PickVoice;

	typedef bool(__thiscall* _PickGender)(const FactionProps* factionProps, VoiceRoles& pickedGender);
	extern _PickGender PickGender;

	struct VoiceProperties
	{
		uint voiceId;
		uint rolesMask;
		st6::map<uint, int> permutationCounts;
	};

	typedef bool(__thiscall* _SupportsRoles)(const VoiceProperties* voiceProperties, uint rolesMask);
	extern _SupportsRoles SupportsRoles;

	typedef VoiceProperties*(__cdecl* _FindVoiceProperties)(const uint& voiceId);
	extern _FindVoiceProperties FindVoiceProperties;
}