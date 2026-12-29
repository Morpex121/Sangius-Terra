#include "Modules/ModuleManager.h"

class FSangiusPhysicsEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE_LOG(LogTemp, Log, TEXT("SangiusPhysicsEditor module started (Sangius Physics Lab UI is not implemented in bootstrap)"));
	}

	virtual void ShutdownModule() override
	{
		UE_LOG(LogTemp, Log, TEXT("SangiusPhysicsEditor module stopped"));
	}
};

IMPLEMENT_MODULE(FSangiusPhysicsEditorModule, SangiusPhysicsEditor)
