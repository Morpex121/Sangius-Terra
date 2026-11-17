#include "RuneRoomPayerTestListener.h"
#include "RuneCasterComponent.h"
#include "RuneLoadoutComponent.h"

void URuneRoomPayerTestListener::ReceiveOverload(const FResonanceOverloadRecord& Record)
{
#if WITH_DEV_AUTOMATION_TESTS
 ++Calls; Last=Record;
 if(Loadout.IsValid() && !Replacement.IsEmpty()) Loadout->DebugSetPendingChainForTesting(Replacement);
 if(bUnregisterCaster && Caster.IsValid()) Caster->UnregisterComponent();
 if(bRecast && Caster.IsValid()) RecastResult=Caster->CastAtCursor();
#endif
}
