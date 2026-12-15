#include "Controller.h"

std::unordered_map<std::string, FactoryFn> factories;
std::unordered_set<IDLL*> instances;

bool RegisterFLSRControllerFactory(const std::string& name, const FactoryFn factory)
{
	return factories.insert({ name, factory }).second;
}

IDLL* __cdecl CreateInstance(uint controllerId, const char* name, const void* data)
{
	const auto& entry = factories.find(std::string(name));
	if (entry == factories.end())
		return nullptr;
	return *instances.insert(entry->second(controllerId, data)).first;
}

void __cdecl DestroyInstance(IDLL* instance)
{
	const auto& entry = instances.find(instance);
	if (entry == instances.end())
		return;
	//delete instance;
	instances.erase(entry);
}
