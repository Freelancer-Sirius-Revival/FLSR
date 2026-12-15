#pragma once
#include <FLHook.h>

struct IDLL
{
    virtual void HandleMessage(const pub::Controller::EMessage message, void* const data) = 0;
};

typedef IDLL* (*FactoryFn)(const uint controllerId, const void* data);
bool RegisterFLSRControllerFactory(const std::string& name, const FactoryFn factory);

#define DllExport __declspec(dllexport)

extern "C" DllExport IDLL* __cdecl CreateInstance(uint controllerId, const char* instanceName, const void* data);
extern "C" DllExport void __cdecl DestroyInstance(IDLL* instance);
