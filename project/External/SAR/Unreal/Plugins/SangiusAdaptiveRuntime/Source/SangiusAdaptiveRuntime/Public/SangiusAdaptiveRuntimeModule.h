// SOURCE_CREATED ONLY (not compiled/loaded in SAR-BOOTSTRAP).
#pragma once

#include "Modules/ModuleManager.h"

class FSangiusAdaptiveRuntimeModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
};
