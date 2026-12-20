#include "Carrier.h"
#include <algorithm>
#include "Cloak.h"
#include "Plugin.h"

/**
* CARRIER PLUGIN
*
* by Skotty
* 
* Players can dock to Carriers when:
    Player and Carrier are in same Group
    Carrier has slots free
    Player is no carrier
    Player is completely uncloaked
    Carrier is completely uncloaked

* Players cannot launch from Carrier when:
    Carrier is cloaked
    Carrier is in Tradelane
    Carrier is docking with jump object/in jump tunnel

* Players will always launch to:
    Carrier's position in space
    Carrier's spawn base when it is docked, or dead, or dead and in char menu
    Last dock-in position/last Carrier's base when Carrier does not exist (offline/sold/char-menu)
    Last non-carrier base of Player or Carrier after repeated respawn to non-existing carrier.

* Save last dock state with carriers

* Slots will be filled when:
    Player enters the Carrier

* Slots will be freed when:
    Carrier sells ship
    Player lands on a different base
    Player leaves carrier while Carrier is not logged in
    Player (forcefully gets) unassigned & leaves carrier
*/

namespace Carrier
{
    struct CarrierDefinition
    {
        uint shipArchetypeId = 0;
        uint slots = 0;
        std::wstring baseNickname = L"";
        uint baseId = 0;
        Vector dockOffset = { 0,0,0 };
    };
    std::unordered_map<uint, CarrierDefinition> carrierDefinitionByShipArchetypeId;

    enum class DockState
    {
        Docked,
        Undocked,
        Undocking
    };

    struct CarrierAssignment
    {
        std::string characterFileName = "";
        std::string carrierFileName = "";
        uint carrierShiparchId = 0;
        bool assigned = false;
        DockState dockState = DockState::Undocked;
    };
    std::unordered_map<uint, CarrierAssignment> carrierAssignmentByCharacterFileNameId;
    std::unordered_map<uint, std::wstring> lastRegularBaseNameByCharacterFileNameId;

    struct Location
    {
        uint systemId = 0;
        Vector position;
        Matrix orientation;
    };
    std::unordered_map<uint, Location> dockLocationByCharacterFileNameIds;

    struct UndockPath
    {
        std::vector<uint> remainingJumpObjIds;
        Location lastDockLocation;
    };
    std::unordered_map<uint, UndockPath> undockPathByClientId;

    std::unordered_map<uint, std::vector<uint>> shortestSystemPathToTargets;
    // The order of systems to jump through is reversed to use pop_back() when traversing a path.
    std::unordered_map<uint, std::vector<uint>> shortestJumpObjectPathToTargets;

    uint dockSystemId = 0;
    float dockRadius = 100.0f;

    std::unordered_map<uint, uint> carrierClientIdInJumpWithDestination;

    static std::string GetCarrierMapFilePath()
    {
        return scAcctPath + "\\carriers.ini";
    }

    static uint FindClientIdByCharFileName(const std::string& characterFileName)
    {
        PlayerData* playerData = nullptr;
        while (playerData = Players.traverse_active(playerData))
        {
            std::wstring otherCharacterFileName;
            if (HkGetCharFileName(ARG_CLIENTID(playerData->iOnlineID), otherCharacterFileName) == HKE_OK && wstos(otherCharacterFileName).compare(characterFileName) == 0)
                return playerData->iOnlineID;
        }
        return -1;
    }

    static std::string GetCharacterFileName(const uint clientId)
    {
        if(!HkIsValidClientID(clientId) || HkIsInCharSelectMenu(clientId))
            return "";
        std::wstring characterFileNameWS;
        if (HkGetCharFileName(ARG_CLIENTID(clientId), characterFileNameWS) != HKE_OK)
            return "";
        return wstos(characterFileNameWS);
    }

    /**
    * Assigning a character to a carrier means they will respawn from this carrier each time they die.
    */
    static void AssignCharacterToCarrier(const std::string& characterFileName, const std::string& carrierFileName, const uint carrierShiparchId)
    {
        const uint characterFileNameId = CreateID(characterFileName.c_str());
        carrierAssignmentByCharacterFileNameId[characterFileNameId].characterFileName = characterFileName;
        carrierAssignmentByCharacterFileNameId[characterFileNameId].carrierFileName = carrierFileName;
        carrierAssignmentByCharacterFileNameId[characterFileNameId].assigned = true;
        carrierAssignmentByCharacterFileNameId[characterFileNameId].carrierShiparchId = carrierShiparchId;
        const std::string carrierFilePath = GetCarrierMapFilePath();
        IniWrite(carrierFilePath, characterFileName, "assignment", carrierFileName + ", true");
        IniWrite(carrierFilePath, characterFileName, "carrier_shiparchetype", std::to_string(carrierShiparchId));
    }

    /**
    * Unassigning a character from a carrier means they will still only spawn from the carrier one last time.
    */
    static void UnassignCharacterFromCarrier(const std::string& characterFileName)
    {
        const uint characterFileNameId = CreateID(characterFileName.c_str());
        if (!carrierAssignmentByCharacterFileNameId.contains(characterFileNameId))
            return;
        carrierAssignmentByCharacterFileNameId.at(characterFileNameId).assigned = false;
        IniWrite(GetCarrierMapFilePath(), characterFileName, "assignment", carrierAssignmentByCharacterFileNameId.at(characterFileNameId).carrierFileName + ", false");
    }

    static void DeleteCharacterCarrierDockLocation(const std::string& characterFileName)
    {
        const uint characterFileNameId = CreateID(characterFileName.c_str());
        if (!dockLocationByCharacterFileNameIds.contains(characterFileNameId))
            return;
        dockLocationByCharacterFileNameIds.erase(characterFileNameId);
        IniDelete(GetCarrierMapFilePath(), characterFileName, "carrier_dock_location");
    }

    static void RemoveCharacterFromCarrier(const std::string characterFileName)
    {
        const uint characterFileNameId = CreateID(characterFileName.c_str());
        if (!carrierAssignmentByCharacterFileNameId.contains(characterFileNameId))
            return;
        const std::string& carrierFilePath = GetCarrierMapFilePath();
        carrierAssignmentByCharacterFileNameId.erase(characterFileNameId);
        IniDelete(carrierFilePath, characterFileName, "assignment");
        IniDelete(carrierFilePath, characterFileName, "dock_state");
        IniDelete(carrierFilePath, characterFileName, "carrier_shiparchetype");
    }

    static std::string GetAssignedCarrierFileName(const uint characterFileNameId)
    {
        const auto& entry = carrierAssignmentByCharacterFileNameId.find(characterFileNameId);
        return entry != carrierAssignmentByCharacterFileNameId.end() ? carrierAssignmentByCharacterFileNameId.at(characterFileNameId).carrierFileName : "";
    }

    static bool IsCarrierBase(const uint baseId)
    {
        for (const auto& carrierDefinition : carrierDefinitionByShipArchetypeId)
        {
            if (carrierDefinition.second.baseId == baseId)
                return true;
        }
        return false;
    }

    static void SaveCharacterLastRegularBase(const std::string& characterFileName, const uint baseId)
    {
        if (IsCarrierBase(baseId))
            return;
        const std::wstring& baseName = HkGetBaseNickByID(baseId);
        lastRegularBaseNameByCharacterFileNameId[CreateID(characterFileName.c_str())] = baseName;
        IniWrite(GetCarrierMapFilePath(), characterFileName, "last_regular_base", wstos(baseName));
    }

    static void SaveCharacterCarrierDockLocation(const std::string& characterFileName, const uint systemId, const Vector& position, const Matrix& orientation)
    {
        const uint characterFileNameId = CreateID(characterFileName.c_str());
        Location location;
        location.systemId = systemId;
        location.position = position;
        location.orientation = orientation;
        dockLocationByCharacterFileNameIds[characterFileNameId] = location;
        IniWrite(GetCarrierMapFilePath(), characterFileName, "carrier_dock_location", std::to_string(systemId) + ", " +
            std::to_string(position.x) + ", " + std::to_string(position.y) + ", " + std::to_string(position.z) + ", " +
            std::to_string(orientation.data[0][0]) + ", " + std::to_string(orientation.data[0][1]) + ", " + std::to_string(orientation.data[0][2]) + ", " +
            std::to_string(orientation.data[1][0]) + ", " + std::to_string(orientation.data[1][1]) + ", " + std::to_string(orientation.data[1][2]) + ", " +
            std::to_string(orientation.data[2][0]) + ", " + std::to_string(orientation.data[2][1]) + ", " + std::to_string(orientation.data[2][2])
        );
    }

    static void SaveCharacterDockState(const std::string& characterFileName, const DockState dockState)
    {
        const uint characterFileNameId = CreateID(characterFileName.c_str());
        carrierAssignmentByCharacterFileNameId[characterFileNameId].dockState = dockState;
        std::string dockStateString;
        switch (dockState)
        {
            case DockState::Docked:
                dockStateString = "docked";
                break;
            case DockState::Undocked:
                dockStateString = "undocked";
                break;
            case DockState::Undocking:
                dockStateString = "undocking";
                break;
        }
        IniWrite(GetCarrierMapFilePath(), characterFileName, "dock_state", dockStateString);
    }

    static void ReadCharacterData()
    {
        INI_Reader ini;
        if (ini.open(GetCarrierMapFilePath().c_str(), false))
        {
            while (ini.read_header())
            {
                const std::string characterFileName = std::string(ini.get_header_ptr());
                const uint characterFileNameId = CreateID(characterFileName.c_str());
                while (ini.read_value())
                {
                    CarrierAssignment& assignment = carrierAssignmentByCharacterFileNameId[characterFileNameId];
                    if (ini.is_value("assignment"))
                    {
                        assignment.characterFileName = characterFileName;
                        assignment.carrierFileName = ini.get_value_string(0);
                        assignment.assigned = ini.get_bool(1);
                    }
                    if (ini.is_value("carrier_shiparchetype"))
                        assignment.carrierShiparchId = ini.get_value_int(0);
                    if (ini.is_value("dock_state"))
                    {
                        std::string dockState = ini.get_value_string(0);
                        std::transform(dockState.begin(), dockState.end(), dockState.begin(), ::tolower);
                        if (dockState.compare("undocked") == 0)
                            assignment.dockState = DockState::Undocked;
                        else if (dockState.compare("undocking") == 0)
                            assignment.dockState = DockState::Undocking;
                        else if (dockState.compare("docked") == 0)
                            assignment.dockState = DockState::Docked;
                    }
                    if (ini.is_value("last_regular_base"))
                        lastRegularBaseNameByCharacterFileNameId[characterFileNameId] = stows(std::string(ini.get_value_string(0)));
                    if (ini.is_value("carrier_dock_location"))
                    {
                        Location& location = dockLocationByCharacterFileNameIds[characterFileNameId];
                        location.systemId = ini.get_value_int(0);
                        location.position.x = ini.get_value_float(1);
                        location.position.y = ini.get_value_float(2);
                        location.position.z = ini.get_value_float(3);
                        location.orientation.data[0][0] = ini.get_value_float(4);
                        location.orientation.data[0][1] = ini.get_value_float(5);
                        location.orientation.data[0][2] = ini.get_value_float(6);
                        location.orientation.data[1][0] = ini.get_value_float(7);
                        location.orientation.data[1][1] = ini.get_value_float(8);
                        location.orientation.data[1][2] = ini.get_value_float(9);
                        location.orientation.data[2][0] = ini.get_value_float(10);
                        location.orientation.data[2][1] = ini.get_value_float(11);
                        location.orientation.data[2][2] = ini.get_value_float(12);
                    }
                }
            }
            ini.close();
        }
    }

    static void LoadSettings()
    {
        char currentDirectory[MAX_PATH];
        GetCurrentDirectory(sizeof(currentDirectory), currentDirectory);
        const std::string configFilePath = std::string(currentDirectory) + "\\flhook_plugins\\FLSR-Carrier.cfg";

        carrierDefinitionByShipArchetypeId.clear();
        INI_Reader ini;
        if (ini.open(configFilePath.c_str(), false))
        {
            while (ini.read_header())
            {
                if (ini.is_header("General"))
                {
                    while (ini.read_value())
                    {
                        if (ini.is_value("dock_system"))
                            dockSystemId = CreateID(ini.get_value_string(0));
                        if (ini.is_value("dock_radius"))
                            dockRadius = ini.get_value_float(0);
                    }
                }

                if (ini.is_header("Ship"))
                {
                    CarrierDefinition definition;
                    while (ini.read_value())
                    {
                        if (ini.is_value("ship_nickname"))
                            definition.shipArchetypeId = CreateID(ini.get_value_string(0));
                        else if (ini.is_value("slots"))
                            definition.slots = ini.get_value_int(0);
                        else if (ini.is_value("base_nickname"))
                        {
                            definition.baseNickname = stows(ini.get_value_string(0));
                            definition.baseId = CreateID(ini.get_value_string(0));
                        }
                        else if (ini.is_value("dock_offset"))
                        {
                            definition.dockOffset = ini.get_vector();
                        }
                    }
                    if (definition.shipArchetypeId && ((definition.slots > 0 && !definition.baseNickname.empty()) || definition.slots == 0))
                        carrierDefinitionByShipArchetypeId[definition.shipArchetypeId] = definition;
                }
            }
            ini.close();
        }

        if (!dockSystemId)
            return;

        std::string systemsShortestPathFilePath = "";
        if (ini.open("freelancer.ini", false))
        {
            while (ini.read_header() && systemsShortestPathFilePath.empty())
            {
                if (ini.is_header("Freelancer"))
                {
                    while (ini.read_value())
                    {
                        if (ini.is_value("data path"))
                        {
                            systemsShortestPathFilePath = ini.get_value_string(0);
                            systemsShortestPathFilePath += "\\UNIVERSE\\systems_shortest_path.ini";
                            break;
                        }
                    }
                }
            }
            ini.close();
        }

        if (!systemsShortestPathFilePath.empty() && ini.open(systemsShortestPathFilePath.c_str(), false))
        {
            while (ini.read_header())
            {
                if (ini.is_header("SystemConnections"))
                {
                    while (ini.read_value())
                    {
                        if (ini.is_value("Path") && CreateID(ini.get_value_string(0)) == dockSystemId)
                        {
                            const uint targetId = CreateID(ini.get_value_string(1));
                            if (!targetId)
                                continue;
                            uint pos = 2;
                            std::string value = ini.get_value_string(pos++);
                            while (!value.empty())
                            {
                                shortestSystemPathToTargets[targetId].push_back(CreateID(value.c_str()));
                                value = ini.get_value_string(pos++);
                            }
                        }
                    }
                }
            }
            ini.close();
        }
    }

    bool initialized = false;

    // This must be executed AFTER LoadSettings and when the game data has already been stored to memory.
    void InitializeWithGameData()
    {
        if (initialized)
            return;
        initialized = true;

        ConPrint(L"Initializing Carrier... ");

        HkLoadStringDLLs();

        LoadSettings();

        std::vector<CSolar*> jumpObjects;
        CSolar* solar = static_cast<CSolar*>(CObject::FindFirst(CObject::CSOLAR_OBJECT));
        while (solar != NULL)
        {
            if (solar->get_type() == ObjectType::JumpHole)
                jumpObjects.push_back(solar);
            solar = static_cast<CSolar*>(solar->FindNext());
        }

        for (const auto& systemPath : shortestSystemPathToTargets)
        {
            std::vector<uint> foundJumpObjectIds;
            for (size_t index = 1; index < systemPath.second.size(); index++)
            {
                for (const auto& jumpObject : jumpObjects)
                {
                    if (jumpObject->system == systemPath.second.at(index - 1) && jumpObject->get_dest_system() == systemPath.second.at(index))
                    {
                        foundJumpObjectIds.push_back(jumpObject->get_id());
                        break;
                    }
                }
            }
            // Only keep those entries which have the same amount of jump objects as system transitions are necessary (systemPath - 1). Otherwise it would be an incomplete path.
            if (foundJumpObjectIds.size() == systemPath.second.size() - 1)
            {
                std::reverse(foundJumpObjectIds.begin(), foundJumpObjectIds.end());
                shortestJumpObjectPathToTargets[systemPath.first] = foundJumpObjectIds;
            }
        }

        ReadCharacterData();

        ConPrint(L"Done\n");
    }

    static bool AreInSameGroup(const uint clientAId, const uint clientBId)
    {
        if (!HkIsValidClientID(clientAId) || !HkIsValidClientID(clientBId))
            return false;

        std::list<GROUP_MEMBER> members;
        if (HkGetGroupMembers(ARG_CLIENTID(clientAId), members) == HKE_OK)
        {
            for (const auto& member : members)
            {
                if (member.iClientID == clientBId)
                    return true;
            }
        }
        return false;
    }

    static bool IsCarrier(const uint clientId)
    {
        uint shiparchId;
        pub::Player::GetShipID(clientId, shiparchId);
        const auto& entry = carrierDefinitionByShipArchetypeId.find(shiparchId);
        return entry != carrierDefinitionByShipArchetypeId.end() && entry->second.slots > 0;
    }

    static bool TryDock(const uint clientId)
    {
        const std::string& clientFileName = GetCharacterFileName(clientId);
        if (clientFileName.empty())
            return false;

        uint systemId;
        pub::Player::GetSystem(clientId, systemId);
        if (!systemId)
            return false;

        uint shipId;
        pub::Player::GetShip(clientId, shipId);
        if (!shipId)
            return false;

        uint targetId;
        pub::SpaceObj::GetTarget(shipId, targetId);
        if (!targetId)
            return false;

        const uint targetClientId = HkGetClientIDByShip(targetId);
        if (!targetClientId)
            return false;

        if (!IsCarrier(targetClientId))
            return false;

        uint targetShiparchId;
        pub::Player::GetShipID(targetClientId, targetShiparchId);
        if (!targetShiparchId)
            return false;

        const std::string& targetFileName = GetCharacterFileName(targetClientId);
        if (targetFileName.empty())
            return false;

        uint clientShiparchId;
        pub::Player::GetShipID(clientId, clientShiparchId);
        if (carrierDefinitionByShipArchetypeId.contains(clientShiparchId))
        {
            PrintUserCmdText(clientId, L"Your ship is too big for carriers!");
            pub::Player::SendNNMessage(clientId, CreateID("cannot_dock"));
            return false;
        }

        if (Cloak::GetClientCloakState(clientId) != Cloak::CloakState::Uncloaked)
        {
            PrintUserCmdText(clientId, L"Docking with activated cloak not possible!");
            pub::Player::SendNNMessage(clientId, CreateID("cannot_dock"));
            return false;
        }

        if (!AreInSameGroup(clientId, targetClientId))
        {
            PrintUserCmdText(clientId, L"The carrier must be in the same group with you!");
            pub::Player::SendNNMessage(clientId, CreateID("dock_disallowed"));
            return false;
        }

        if (Cloak::GetClientCloakState(targetClientId) != Cloak::CloakState::Uncloaked)
        {
            PrintUserCmdText(clientId, L"The carrier must be fully uncloaked to dock!");
            pub::Player::SendNNMessage(clientId, CreateID("cannot_dock"));
            return false;
        }

        //const uint targetFileNameId = CreateID(targetFileName.c_str());
        //uint filledSlots = 0;
        //for (const auto& assignment : carrierAssignmentByCharacterFileNameId)
        //{
        //    if (!assignment.second.carrierFileName.empty() && CreateID(assignment.second.carrierFileName.c_str()) == targetFileNameId)
        //        filledSlots++;
        //}

        const auto& carrierDefinition = carrierDefinitionByShipArchetypeId.at(targetShiparchId);

        //if (filledSlots >= carrierDefinition.slots)
        //{
        //    PrintUserCmdText(clientId, L"The carrier is already full!");
        //    pub::Player::SendNNMessage(clientId, CreateID("cannot_dock"));
        //    return false;
        //}

        Vector shipVector;
        Matrix shipRotation;
        pub::SpaceObj::GetLocation(shipId, shipVector, shipRotation);
        Vector targetVector;
        Matrix targetRotation;
        pub::SpaceObj::GetLocation(targetId, targetVector, targetRotation);
        TranslateY(targetVector, targetRotation, carrierDefinition.dockOffset.x);
        TranslateZ(targetVector, targetRotation, carrierDefinition.dockOffset.y);
        TranslateX(targetVector, targetRotation, carrierDefinition.dockOffset.z);
        if (HkDistance3D(shipVector, targetVector) > dockRadius)
        {
            PrintUserCmdText(clientId, L"Too far away from carrier's dock!");
            pub::Player::SendNNMessage(clientId, CreateID("nnv_dock_too_far"));
            return false;
        }

        if (HkBeam(ARG_CLIENTID(clientId), carrierDefinition.baseNickname) == HKE_OK)
        {
            AssignCharacterToCarrier(clientFileName, targetFileName, carrierDefinition.shipArchetypeId);
            SaveCharacterCarrierDockLocation(clientFileName, systemId, shipVector, shipRotation);
            return true;
        }
        return false;
    }

    static uint FindCarrierClientIdBySlottedClientId(const uint slottedClientId)
    {
        const auto& slottedClientCharacterFileName = GetCharacterFileName(slottedClientId);
        if (slottedClientCharacterFileName.empty())
            return 0;

        const auto& carrierFileName = GetAssignedCarrierFileName(CreateID(slottedClientCharacterFileName.c_str()));
        if (carrierFileName.empty())
            return 0;

        return FindClientIdByCharFileName(carrierFileName);
    }

    enum class CarrierStatus
    {
        InSpace,
        OnBase,
        InTradeLane,
        Jumping,
        Cloaked,
        Dead,
        NotACarrier,
        CharacterMenu,
        Offline,
        Unassigned
    };

    struct CarrierStatusResult
    {
        CarrierStatus status;
        uint launchDestination;
        CarrierStatusResult(const CarrierStatus& status, const uint launchDestinationd) :
            status(status),
            launchDestination(launchDestination)
        {}
    };

    static CarrierStatusResult GetCarrierStatus(const std::string& carrierFileName)
    {
        if (carrierFileName.empty())
            return CarrierStatusResult(CarrierStatus::Unassigned, 0);

        const uint clientId = FindClientIdByCharFileName(carrierFileName);
        if (!HkIsValidClientID(clientId))
            return CarrierStatusResult(CarrierStatus::Offline, 0);

        if (!IsCarrier(clientId))
            return CarrierStatusResult(CarrierStatus::NotACarrier, 0);

        uint baseId = 0;
        pub::Player::GetBase(clientId, baseId);
        if (baseId)
            return CarrierStatusResult(CarrierStatus::OnBase, baseId);

        uint shipId, systemId = 0;
        pub::Player::GetShip(clientId, shipId);
        pub::Player::GetSystem(clientId, systemId);
        if (!shipId)
            return CarrierStatusResult(!systemId ? CarrierStatus::CharacterMenu : CarrierStatus::Dead, 0);

        if (carrierClientIdInJumpWithDestination.contains(clientId))
            return CarrierStatusResult(CarrierStatus::Jumping, carrierClientIdInJumpWithDestination.at(clientId));

        IObjRW* inspect;
        StarSystem* starSystem;
        if (GetShipInspect(shipId, inspect, starSystem) && dynamic_cast<CShip*>(inspect->cobj)->is_using_tradelane())
            return CarrierStatusResult(CarrierStatus::InTradeLane, systemId);

        if (Cloak::GetClientCloakState(clientId) != Cloak::CloakState::Uncloaked)
            return CarrierStatusResult(CarrierStatus::Cloaked, systemId);

        return CarrierStatusResult(CarrierStatus::InSpace, systemId);
    }

    static bool TrySkipTravelToCarrier(const uint clientId)
    {
        const uint clientFileNameId = CreateID(GetCharacterFileName(clientId).c_str());
        const auto& carrierFileName = GetAssignedCarrierFileName(clientFileNameId);
        const auto& carrierStatus = GetCarrierStatus(carrierFileName);
        switch (carrierStatus.status)
        {
            case CarrierStatus::OnBase:
            {
                return HkBeam(ARG_CLIENTID(clientId), HkGetBaseNickByID(carrierStatus.launchDestination)) == HKE_OK;
            }

            case CarrierStatus::InTradeLane:
            case CarrierStatus::Jumping:
            case CarrierStatus::Cloaked:
            {
                PrintUserCmdText(clientId, L"Launching from the carrier is temporarily disabled.");
                pub::Player::SendNNMessage(clientId, CreateID("launch_to_space"));
                pub::Player::SendNNMessage(clientId, CreateID("cancelled"));
                // Beam back to where the player came from.
                const uint shiparchId = carrierAssignmentByCharacterFileNameId.at(clientFileNameId).carrierShiparchId;
                const auto& carrierDefinitionEntry = carrierDefinitionByShipArchetypeId.find(shiparchId);
                return carrierDefinitionEntry != carrierDefinitionByShipArchetypeId.end() && HkBeam(ARG_CLIENTID(clientId), carrierDefinitionEntry->second.baseNickname) == HKE_OK;
            }

            case CarrierStatus::Dead:
            {
                const auto& laseBaseEntry = lastRegularBaseNameByCharacterFileNameId.find(CreateID(carrierFileName.c_str()));
                return laseBaseEntry != lastRegularBaseNameByCharacterFileNameId.end() && HkBeam(ARG_CLIENTID(clientId), laseBaseEntry->second) == HKE_OK;
            }
        }
        return false;
    }

    enum class JumpState
    {
        NoJumpPath,
        DestinationReached,
        Jumping,
        Error
    };

    static JumpState TryJumpToNextSystem(const uint clientId)
    {
        const auto& undockPathEntry = undockPathByClientId.find(clientId);
        if (undockPathEntry == undockPathByClientId.end())
            return JumpState::NoJumpPath;

        if (undockPathEntry->second.remainingJumpObjIds.empty())
            return JumpState::DestinationReached;

        uint shipId;
        pub::Player::GetShip(clientId, shipId);
        if (shipId)
        {
            pub::SpaceObj::InstantDock(shipId, undockPathEntry->second.remainingJumpObjIds.back(), 1);
            undockPathEntry->second.remainingJumpObjIds.pop_back();
            return JumpState::Jumping;
        }
        return JumpState::Error;
    }

    static void TryReachCarrier(const uint clientId)
    {
        const std::string& clientFileName = GetCharacterFileName(clientId);
        if (clientFileName.empty())
            return;

        const auto& undockPathEntry = undockPathByClientId.find(clientId);
        if (undockPathEntry != undockPathByClientId.end() && undockPathEntry->second.lastDockLocation.systemId)
        {
            // Try to jump to the carrier.
            switch (TryJumpToNextSystem(clientId))
            {
                // The player reached the destination system and should now be moved to the last docking location.
                case JumpState::DestinationReached:
                {
                    const auto& location = undockPathByClientId.at(clientId).lastDockLocation;
                    HkRelocateClient(clientId, location.position, location.orientation);
                    undockPathByClientId.erase(clientId);
                    RemoveCharacterFromCarrier(clientFileName);
                    DeleteCharacterCarrierDockLocation(clientFileName);
                    return;
                }

                // The player is still on the way to the target system.
                case JumpState::Jumping:
                    return;
            }
            return;
        }

        if (TrySkipTravelToCarrier(clientId))
            return;

        // Try to jump to the carrier.
        switch (TryJumpToNextSystem(clientId))
        {
            // The player reached the destination system and should now be moved to the carrier.
            case JumpState::DestinationReached:
            {
                uint carrierShiparchId, carrierShipId;
                pub::Player::GetShipID(carrierId, carrierShiparchId);
                pub::Player::GetShip(carrierId, carrierShipId);
                if (!carrierShiparchId || !carrierShipId)
                    return;
                const auto& carrierDefinitionEntry = carrierDefinitionByShipArchetypeId.find(carrierShiparchId);
                if (carrierDefinitionEntry == carrierDefinitionByShipArchetypeId.end())
                    return;
                Vector carrierVector;
                Matrix carrierRotation;
                pub::SpaceObj::GetLocation(carrierShipId, carrierVector, carrierRotation);
                const auto& dockOffset = carrierDefinitionEntry->second.dockOffset;
                TranslateY(carrierVector, carrierRotation, dockOffset.x);
                TranslateZ(carrierVector, carrierRotation, dockOffset.y);
                TranslateX(carrierVector, carrierRotation, dockOffset.z);
                HkRelocateClient(clientId, carrierVector, carrierRotation);
                undockPathByClientId.erase(clientId);
                if (carrierAssignmentByCharacterFileNameId.at(clientFileNameId).assigned)
                    SaveCharacterDockState(clientFileName, DockState::Undocked);
                else
                {
                    RemoveCharacterFromCarrier(clientFileName);
                    DeleteCharacterCarrierDockLocation(clientFileName);
                }
                return;
            }

            // The player is still on the way to the target system.
            case JumpState::Jumping:
                return;
        }

        return;
    }

    static void SendMessageToAllDockedClients(const std::string& carrierFileName, const std::wstring& message)
    {
        for (const auto& assignment : carrierAssignmentByCharacterFileNameId)
        {
            if (assignment.second.carrierFileName == carrierFileName)
            {
                if (const uint otherClientId = FindClientIdByCharFileName(assignment.second.characterFileName); HkIsValidClientID(otherClientId))
                    PrintUserCmdText(otherClientId, message);
            }
        }
    }

    static void SendCarrierStatusMessage(const std::string& carrierCharacterFileName, const CarrierStatusResult& statusResult)
    {
        std::wstring message = L"";
        switch (statusResult.status)
        {
            case CarrierStatus::InSpace:
            {
                message = L"The carrier is in " + HkGetWStringFromIDS(Universe::get_system(statusResult.launchDestination)->strid_name) + L". Launch into space allowed.";
                break;
            }
            case CarrierStatus::OnBase:
            {
                message = L"The carrier docked to " + HkGetWStringFromIDS(Universe::get_base(statusResult.launchDestination)->iBaseIDS) + L". Launch will disembark you there.";
                break;
            }
            case CarrierStatus::InTradeLane:
            {
                message = L"The carrier is inside a Trade Lane in " + HkGetWStringFromIDS(Universe::get_system(statusResult.launchDestination)->strid_name) + L". Launch impossible.";
                break;
            }
            case CarrierStatus::Jumping:
            {
                message = L"The carrier is jumping to " + HkGetWStringFromIDS(Universe::get_system(statusResult.launchDestination)->strid_name) + L". Launch impossible.";
                break;
            }
            case CarrierStatus::Cloaked:
            {
                message = L"The carrier is cloaked in " + HkGetWStringFromIDS(Universe::get_system(statusResult.launchDestination)->strid_name) + L". Launch impossible.";
                break;
            }
            case CarrierStatus::Dead:
            case CarrierStatus::NotACarrier:
            case CarrierStatus::CharacterMenu:
            case CarrierStatus::Offline:
            case CarrierStatus::Unassigned:
            {
                std::wstring messageBeginning;
                switch (statusResult.status)
                {
                    case CarrierStatus::Dead:          messageBeginning = L"The carrier is destroyed."; break;
                    case CarrierStatus::NotACarrier:   messageBeginning = L"The carrier switched its ship."; break;
                    case CarrierStatus::CharacterMenu: messageBeginning = L"The carrier is unavailable."; break;
                    case CarrierStatus::Offline:       messageBeginning = L"The carrier is offline."; break;
                    case CarrierStatus::Unassigned:    messageBeginning = L"The carrier is no longer existent."; break;
                }
                for (const auto& assignment : carrierAssignmentByCharacterFileNameId)
                {
                    if (assignment.second.carrierFileName == carrierCharacterFileName)
                    {
                        if (const uint otherClientId = FindClientIdByCharFileName(assignment.second.characterFileName); HkIsValidClientID(otherClientId))
                        {
                            std::wstring messageEnd = L"ERROR: No launch destination found!";
                            const uint otherCharacterFileNameId = CreateID(assignment.second.characterFileName.c_str());
                            if (const auto& lastLocationEntry = dockLocationByCharacterFileNameIds.find(otherCharacterFileNameId); lastLocationEntry != dockLocationByCharacterFileNameIds.end())
                            {
                                messageEnd = L" Launch will disembark you to your last dock-in location into " + HkGetWStringFromIDS(Universe::get_system(lastLocationEntry->second.systemId)->strid_name) + L".";
                            }
                            else if (const auto& lastDockEntry = lastRegularBaseNameByCharacterFileNameId.find(otherCharacterFileNameId); lastDockEntry != lastRegularBaseNameByCharacterFileNameId.end())
                            {
                                const std::string& baseName = wstos(lastDockEntry->second);
                                uint baseResourceId = 0;
                                for (const auto& baseEntry : lstBases)
                                {
                                    if (baseEntry.scBasename == baseName)
                                    {
                                        baseResourceId = baseEntry.iBaseIDS;
                                        break;
                                    }
                                }
                                if (baseResourceId)
                                    messageEnd = L" Launch will disembark you on " + HkGetWStringFromIDS(baseResourceId) + L".";
                            }
                            PrintUserCmdText(otherClientId, messageBeginning + messageEnd);
                        }
                    }
                }
                break;
            }
        }
        if (!message.empty())
            SendMessageToAllDockedClients(carrierCharacterFileName, message);
    }

    int __cdecl Dock_Call(unsigned int const& shipId, unsigned int const& dockTargetId, int dockPortIndex, enum DOCK_HOST_RESPONSE response)
    {
        if (const uint clientId = HkGetClientIDByShip(shipId); clientId && IsCarrier(clientId))
        {
            const auto& jumpDestination = carrierClientIdInJumpWithDestination.find(clientId);
            const uint oldDestinationSystemId = jumpDestination != carrierClientIdInJumpWithDestination.end() ? jumpDestination->second : 0;
            bool abortedDock = carrierClientIdInJumpWithDestination.erase(clientId) > 0;
            if (dockPortIndex >= 0)
            {
                IObjRW* inspect;
                StarSystem* system;
                if (GetShipInspect(dockTargetId, inspect, system) && (inspect->cobj->type & ObjectType::JumpHole || inspect->cobj->type & ObjectType::JumpGate))
                {
                    abortedDock = false;
                    const uint targetSystemId = dynamic_cast<CSolar*>(inspect->cobj)->jumpDestSystem;
                    carrierClientIdInJumpWithDestination[clientId] = targetSystemId;
                    if (oldDestinationSystemId != targetSystemId)
                        SendCarrierStatusMessage(GetCharacterFileName(clientId), CarrierStatusResult(CarrierStatus::Jumping, targetSystemId));
                }
            }

            if (abortedDock)
            {
                uint systemId;
                pub::Player::GetSystem(clientId, systemId);
                SendCarrierStatusMessage(GetCharacterFileName(clientId), CarrierStatusResult(CarrierStatus::InSpace, systemId));
            }
        }
        returncode = DEFAULT_RETURNCODE;
        return 0;
    }

    void __stdcall BaseEnter_After(unsigned int baseId, unsigned int clientId)
    {
        carrierClientIdInJumpWithDestination.erase(clientId);
        undockPathByClientId.erase(clientId);

        const std::string& characterFileName = GetCharacterFileName(clientId);
        if (characterFileName.empty())
        {
            returncode = DEFAULT_RETURNCODE;
            return;
        }

        if (IsCarrierBase(baseId))
        {
            SaveCharacterDockState(characterFileName, DockState::Docked);
        }
        else
        {
            SaveCharacterLastRegularBase(characterFileName, baseId);
            // Unassign the player from a carrier once docked to another base than the carrier's interior.
            RemoveCharacterFromCarrier(characterFileName);
            DeleteCharacterCarrierDockLocation(characterFileName);

            if (IsCarrier(clientId))
            {
                // Set the last undock-point for all assigned players to this base instead of space.
                for (const auto& assignment : carrierAssignmentByCharacterFileNameId)
                {
                    if (assignment.second.carrierFileName == characterFileName)
                    {
                        SaveCharacterLastRegularBase(assignment.second.characterFileName, baseId);
                        DeleteCharacterCarrierDockLocation(assignment.second.characterFileName);
                    }
                }
                SendCarrierStatusMessage(characterFileName, CarrierStatusResult(CarrierStatus::OnBase, baseId));
            }
        }
        returncode = DEFAULT_RETURNCODE;
    }

    void __stdcall PlayerLaunch_After(unsigned int shipId, unsigned int clientId)
    {
        carrierClientIdInJumpWithDestination.erase(clientId);
        undockPathByClientId.erase(clientId);

        const std::string& characterFileName = GetCharacterFileName(clientId);
        if (IsCarrier(clientId))
        {
            uint systemId;
            pub::Player::GetSystem(clientId, systemId);
            SendCarrierStatusMessage(characterFileName, CarrierStatusResult(CarrierStatus::InSpace, systemId));
        }
        else
        {
            const uint characterFileNameId = CreateID(characterFileName.c_str());
            const auto& assignmentEntry = carrierAssignmentByCharacterFileNameId.find(characterFileNameId);
            const bool assigned = assignmentEntry != carrierAssignmentByCharacterFileNameId.end();
            if (assigned && assignmentEntry->second.dockState == DockState::Docked)
            {
                SaveCharacterDockState(characterFileName, DockState::Undocking);
                const uint carrierClientId = FindClientIdByCharFileName(assignmentEntry->second.carrierFileName);
                if (carrierClientId && !TrySkipTravelToCarrier(clientId))
                {
                    uint targetSystemId;
                    pub::Player::GetSystem(carrierClientId, targetSystemId);
                    // If the carrier is not found in any system try to return to the last dock-in position.
                    if (!targetSystemId)
                    {
                        if (const auto& dockLocationEntry = dockLocationByCharacterFileNameIds.find(characterFileNameId); dockLocationEntry != dockLocationByCharacterFileNameIds.end())
                        {
                            undockPathByClientId[clientId].lastDockLocation = dockLocationEntry->second;
                            targetSystemId = undockPathByClientId.at(clientId).lastDockLocation.systemId;
                            RemoveCharacterFromCarrier(characterFileName);
                        }
                    }
                    // If still no target location was found then directly beam back to the last regular base.
                    if (!targetSystemId && lastRegularBaseNameByCharacterFileNameId.contains(characterFileNameId))
                    {
                        if (const auto& lastRegularDockEntry = lastRegularBaseNameByCharacterFileNameId.find(characterFileNameId); lastRegularDockEntry != lastRegularBaseNameByCharacterFileNameId.end())
                            HkBeam(ARG_CLIENTID(clientId), lastRegularDockEntry->second);
                    }
                }
            }
            else if ((assigned && assignmentEntry->second.dockState == DockState::Undocking) || (!assigned && !Players[clientId].exitedBase))
            {
                // Throw the player back to the carrier if they didn't make it to their destination point.
                for (const auto& carrierDefinitionEntry : carrierDefinitionByShipArchetypeId)
                {
                    if (carrierDefinitionEntry.second.baseId == Players[clientId].iLastBaseID)
                    {
                        if (HkBeam(ARG_CLIENTID(clientId), carrierDefinitionEntry.second.baseNickname) != HKE_OK)
                        {
                            if (const auto& lastRegularDockEntry = lastRegularBaseNameByCharacterFileNameId.find(characterFileNameId); lastRegularDockEntry != lastRegularBaseNameByCharacterFileNameId.end())
                                HkBeam(ARG_CLIENTID(clientId), lastRegularDockEntry->second);
                        }

                        if (!assigned)
                        {
                            if (const auto& lastRegularDockEntry = lastRegularBaseNameByCharacterFileNameId.find(characterFileNameId); lastRegularDockEntry != lastRegularBaseNameByCharacterFileNameId.end())
                            {
                                uint baseId;
                                pub::GetBaseID(baseId, wstos(lastRegularDockEntry->second).c_str());
                                if (baseId)
                                    Players[clientId].iLastBaseID = baseId;
                            }
                        }
                    }
                }
            }
        }
        returncode = DEFAULT_RETURNCODE;
    }

    void __stdcall LaunchComplete_After(unsigned int objectId, unsigned int shipId)
    {
        const uint clientId = HkGetClientIDByShip(shipId);
        if (!clientId)
        {
            returncode = DEFAULT_RETURNCODE;
            return;
        }

        const std::string& fileName = GetCharacterFileName(clientId);
        if (fileName.empty())
        {
            returncode = DEFAULT_RETURNCODE;
            return;
        }

        const uint fileNameId = CreateID(fileName.c_str());

        // Check if the undock happened from a carrier base.
        uint baseId;
        pub::SpaceObj::GetDockingTarget(objectId, baseId);
        if (!IsCarrierBase(baseId))
        {
            returncode = DEFAULT_RETURNCODE;
            return;
        }

        uint targetSystemId = 0;
        undockPathByClientId[clientId].lastDockLocation.systemId = 0;
        // Check if the player should try to start from a carrier.
        if (IsLinkedToCarrier(fileNameId))
        {
            const uint carrierId = FindCarrierClientIdBySlottedClientId(clientId);
            if (carrierId)
            {
                uint carrierSystemId;
                pub::Player::GetSystem(carrierId, carrierSystemId);
                if (carrierSystemId)
                    targetSystemId = carrierSystemId;
            }
        }

        // If the carrier is not found in any system try to return to the last dock-in position.
        if (!targetSystemId && dockLocationByCharacterFileNameIds.contains(fileNameId))
        {
            // Target the location where the player docked to the carrier.
            undockPathByClientId.at(clientId).lastDockLocation = dockLocationByCharacterFileNameIds.at(fileNameId);
            targetSystemId = undockPathByClientId.at(clientId).lastDockLocation.systemId;
        }

        // If still no target location was found then directly beam back to the last regular base.
        if (!targetSystemId && lastRegularBaseNameByCharacterFileNameId.contains(fileNameId))
        {
            if (HkBeam(ARG_CLIENTID(clientId), lastRegularBaseNameByCharacterFileNameId.at(fileNameId)) == HKE_OK)
            {
                undockPathByClientId.erase(clientId);
                returncode = DEFAULT_RETURNCODE;
                return;
            }
        }

        // Check if a path to the target system exists.
        if (shortestJumpObjectPathToTargets.contains(targetSystemId))
        {
            undockPathByClientId.at(clientId).remainingJumpObjIds = shortestJumpObjectPathToTargets.at(targetSystemId);
        }
        else
        {
            PrintUserCmdText(clientId, L"BUG: Cannot find target system. Report to developer: " + std::to_wstring(targetSystemId));
            undockPathByClientId.erase(clientId);
        }

        TryReachCarrier(clientId);
        returncode = DEFAULT_RETURNCODE;
    }

    void __stdcall JumpInComplete_After(unsigned int systemId, unsigned int shipId)
    {
        const uint clientId = HkGetClientIDByShip(shipId);
        if (IsCarrier(clientId))
        {
            carrierClientIdInJumpWithDestination.erase(clientId);
            SendCarrierStatusMessage(GetCharacterFileName(clientId), CarrierStatusResult(CarrierStatus::InSpace, systemId));
        }
        else if (!TrySkipTravelToCarrier(clientId))
            TryReachCarrier(clientId);

        returncode = DEFAULT_RETURNCODE;
    }

    static void ClearCarrier(const std::string& carrierFileName)
    {
        const uint carrierFileNameId = CreateID(carrierFileName.c_str());
        std::vector<std::string> characterFileNamesToRemove;
        for (const auto& assignment : carrierAssignmentByCharacterFileNameId)
        {
            if (!assignment.second.carrierFileName.empty() && CreateID(assignment.second.carrierFileName.c_str()) == carrierFileNameId)
                characterFileNamesToRemove.push_back(assignment.second.characterFileName);
        }
        for (const auto& characterFileName : characterFileNamesToRemove)
            RemoveCharacterFromCarrier(characterFileName);
    }

    void __stdcall ReqShipArch_After(unsigned int archetypeId, unsigned int clientId)
    {
        const auto& characterFileName = GetCharacterFileName(clientId);
        SendCarrierStatusMessage(characterFileName, CarrierStatusResult(CarrierStatus::NotACarrier, 0));
        ClearCarrier(characterFileName);
        returncode = DEFAULT_RETURNCODE;
    }

    void __stdcall ShipDestroyed(IObjRW* killedObj, bool killed, uint killerObjId)
    {
        if (killedObj->is_player() && IsCarrier(killedObj->cobj->ownerPlayer))
        {
            const auto& characterFileName = GetCharacterFileName(killedObj->cobj->ownerPlayer);
            if (!characterFileName.empty())
            {
                if (killed)
                {
                    SendCarrierStatusMessage(characterFileName, CarrierStatusResult(CarrierStatus::Dead, 0));
                    // Set the last undock-point for all assigned players to this base instead of space.
                    const auto& lastRegularBaseName = lastRegularBaseNameByCharacterFileNameId.at(CreateID(characterFileName.c_str()));
                    uint baseId = 0;
                    pub::GetBaseID(baseId, wstos(lastRegularBaseName).c_str());
                    for (const auto& assignment : carrierAssignmentByCharacterFileNameId)
                    {
                        if (assignment.second.carrierFileName == characterFileName)
                        {
                            SaveCharacterLastRegularBase(assignment.second.characterFileName, baseId);
                            DeleteCharacterCarrierDockLocation(assignment.second.characterFileName);
                        }
                    }
                }
                else
                {
                    // TODO: Could also mean OFFLINE
                    //SendCarrierStatusMessage(characterFileName, CarrierStatusResult(CarrierStatus::CharacterMenu, 0));
                }
            }
        }
        returncode = DEFAULT_RETURNCODE;
    }

    static void DeleteCharacterFromRecords(const std::string& characterFileName)
    {
        SendCarrierStatusMessage(characterFileName, CarrierStatusResult(CarrierStatus::Unassigned, 0));
        const uint characterFileNameId = CreateID(characterFileName.c_str());
        carrierAssignmentByCharacterFileNameId.erase(characterFileNameId);
        dockLocationByCharacterFileNameIds.erase(characterFileNameId);
        lastRegularBaseNameByCharacterFileNameId.erase(characterFileNameId);
        IniDelSection(GetCarrierMapFilePath(), characterFileName);
        ClearCarrier(characterFileName);
    }

    void __stdcall CreateNewCharacter_After(SCreateCharacterInfo const& info, unsigned int clientId)
    {
        std::wstring characterFileNameWS;
        if (HkGetCharFileName(info.wszCharname, characterFileNameWS) == HKE_OK)
            DeleteCharacterFromRecords(wstos(characterFileNameWS));
        returncode = DEFAULT_RETURNCODE;
    }

    void __stdcall DestroyCharacter_After(CHARACTER_ID const& characterId, unsigned int clientId)
    {
        DeleteCharacterFromRecords(std::string(characterId.charFilename).substr(0, 11));
        returncode = DEFAULT_RETURNCODE;
    }

    static void MoveCharacterInRecords(const std::string& oldCharacterFileName, const std::string& newCharacterFileName)
    {
        const uint oldCharacterFileNameId = CreateID(oldCharacterFileName.c_str());
        const uint newCharacterFileNameId = CreateID(newCharacterFileName.c_str());

        if (carrierAssignmentByCharacterFileNameId.contains(oldCharacterFileNameId))
        {
            carrierAssignmentByCharacterFileNameId[newCharacterFileNameId] = carrierAssignmentByCharacterFileNameId.at(oldCharacterFileNameId);
            carrierAssignmentByCharacterFileNameId[newCharacterFileNameId].characterFileName = newCharacterFileName;
            carrierAssignmentByCharacterFileNameId.erase(oldCharacterFileNameId);
        }

        if (dockLocationByCharacterFileNameIds.contains(oldCharacterFileNameId))
        {
            dockLocationByCharacterFileNameIds[newCharacterFileNameId] = dockLocationByCharacterFileNameIds.at(oldCharacterFileNameId);
            dockLocationByCharacterFileNameIds.erase(oldCharacterFileNameId);
        }

        if (lastRegularBaseNameByCharacterFileNameId.contains(oldCharacterFileNameId))
        {
            lastRegularBaseNameByCharacterFileNameId[newCharacterFileNameId] = lastRegularBaseNameByCharacterFileNameId.at(oldCharacterFileNameId);
            lastRegularBaseNameByCharacterFileNameId.erase(oldCharacterFileNameId);
        }

        const std::string& carrierFilePath = GetCarrierMapFilePath();
        std::list<INISECTIONVALUE> keyValues;
        IniGetSection(carrierFilePath, oldCharacterFileName, keyValues);
        for (const auto& keyValue : keyValues)
            IniWrite(carrierFilePath, newCharacterFileName, keyValue.scKey, keyValue.scValue);
        IniDelSection(carrierFilePath, oldCharacterFileName);

        // Re-assign all clients that are docked to this character.
        for (const auto& assignment : carrierAssignmentByCharacterFileNameId)
        {
            if (!assignment.second.carrierFileName.empty() && CreateID(assignment.second.carrierFileName.c_str()) == oldCharacterFileNameId)
            {
                carrierAssignmentByCharacterFileNameId[assignment.first].carrierFileName = newCharacterFileName;
                IniWrite(carrierFilePath, assignment.second.characterFileName, "assignment", newCharacterFileName + ", " + (assignment.second.assigned ? "true" : "false"));
            }
        }
    }

    std::wstring oldCharacterFileName = L"";

    HK_ERROR HkRename(const std::wstring& charname, const std::wstring& newCharname, bool onlyDelete)
    {
        std::wstring output = L"";
        oldCharacterFileName = HkGetCharFileName(charname, output) == HKE_OK ? output : L"";
        returncode = DEFAULT_RETURNCODE;
        return HKE_OK;
    }

    HK_ERROR HkRename_After(const std::wstring& charname, const std::wstring& newCharname, bool onlyDelete)
    {
        if (!oldCharacterFileName.empty())
        {
            std::wstring newCharacterFileName;
            if (HkGetCharFileName(newCharname, newCharacterFileName) == HKE_OK)
                MoveCharacterInRecords(wstos(oldCharacterFileName), wstos(newCharacterFileName));
        }
        oldCharacterFileName = L"";
        returncode = DEFAULT_RETURNCODE;
        return HKE_OK;
    }

    void UserCmd_Dock(const uint clientId, const std::wstring& wscParam)
    {
        TryDock(clientId);
    }
}