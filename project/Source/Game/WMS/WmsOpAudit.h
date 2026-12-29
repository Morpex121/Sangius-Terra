#pragma once
#include "CoreMinimal.h"
#include <atomic>
namespace WmsOpAudit
{
    inline std::atomic<int32> Violations{0};
    inline std::atomic<int64> WorkerOps{0};
    inline void Record()
    {
        if (IsInGameThread()) ++Violations;
        else ++WorkerOps;
    }
}
