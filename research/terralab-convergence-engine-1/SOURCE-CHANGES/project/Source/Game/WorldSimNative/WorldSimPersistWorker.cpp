#include "WorldSimNative/WorldSimPersistWorker.h"
#include <chrono>
#include <algorithm>
namespace WorldSimNative
{
    static size_t ReceiptCost(const FDedupRecord& R)
    {
        return sizeof(R)+R.Key.size()+R.Digest.size()+R.EventId.size();
    }
    FPersistWorker::FPersistWorker(FExactDedupIndex& Store,size_t MaxRecords,size_t MaxBytes)
        :Index(Store),Capacity(MaxRecords),ByteLimit(MaxBytes),Thread(&FPersistWorker::Run,this) {}
    FPersistWorker::~FPersistWorker(){Shutdown();}
    EAdmission FPersistWorker::Enqueue(const FDedupRecord& R)
    {
        const auto& C=Index.Config();
        const size_t Bytes=ReceiptCost(R);
        if(!Capacity || !C.PendingCapacity || R.Key.empty() || R.Digest.empty() || R.Key.size()>C.MaxKeyBytes ||
            R.Digest.size()>C.MaxDigestBytes || R.EventId.size()>C.MaxEventIdBytes || Bytes>ByteLimit)
            return EAdmission::Invalid;
        {
            std::lock_guard<std::mutex> Guard(Gate);
            if(Stop) return EAdmission::Stopped;
            if(Outstanding>=Capacity || Memory>ByteLimit-Bytes)
            {
                ++Counts.Retryable;
                return EAdmission::Busy;
            }
            Queue.push_back(R);
            ++Counts.Submitted;
            ++Outstanding;
            Memory+=Bytes;
            Counts.Peak=std::max<uint64_t>(Counts.Peak,Outstanding);
            Counts.PeakBytes=std::max<uint64_t>(Counts.PeakBytes,Memory);
        }
        Ready.notify_one();
        return EAdmission::Queued;
    }
    FReceiptStats FPersistWorker::Stats() const
    {
        std::lock_guard<std::mutex> Guard(Gate);
        return Counts;
    }
    FReceiptStats FPersistWorker::Shutdown()
    {
        { std::lock_guard<std::mutex> Guard(Gate);Stop=true; }
        Ready.notify_one();
        if(Thread.joinable()) Thread.join();
        return Stats();
    }
    void FPersistWorker::Run()
    {
        const size_t Limit=std::min<size_t>(Index.Config().PendingCapacity,16384);
        for(;;)
        {
            std::vector<FDedupRecord> Batch;
            size_t Bytes=0;
            {
                std::unique_lock<std::mutex> Guard(Gate);
                Ready.wait(Guard,[this]{return Stop || !Queue.empty();});
                if(Queue.empty() && Stop) return;
                if(!Stop && Queue.size()<Limit)
                    Ready.wait_for(Guard,std::chrono::milliseconds(3),[&]{return Stop || Queue.size()>=Limit;});
                Batch.reserve(std::min(Limit,Queue.size()));
                while(!Queue.empty() && Batch.size()<Limit)
                {
                    Bytes+=ReceiptCost(Queue.front());
                    Batch.push_back(std::move(Queue.front()));
                    Queue.pop_front();
                }
            }
            uint64_t New=0,Duplicates=0,Conflicts=0,Retries=0;
            bool Good=true;
            std::string Failure;
            for(const auto& R:Batch)
            {
                const auto Result=Index.CheckAndRecord(R.Key,R.Digest,R.Seq,R.EventId);
                if(Result.Outcome==EDedupOutcome::Accepted) ++New;
                else if(Result.Outcome==EDedupOutcome::DuplicateSamePayload) ++Duplicates;
                else if(Result.Outcome==EDedupOutcome::Conflict) ++Conflicts;
                else {Failure=Result.Message;Good=false;break;}
            }
            if(Good && New)
            {
                std::string Error;
                Good=Index.Flush(Error);
                while(!Good && Retries<3 && Index.Stats().PendingCount)
                {
                    ++Retries;
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    Good=Index.Flush(Error);
                }
                if(!Good) Failure=Error;
            }
            std::lock_guard<std::mutex> Guard(Gate);
            ++Counts.Batches;
            Counts.Retries+=Retries;
            if(!Good)
            {
                // Refuse further submissions. The authoritative log must replay
                // the entire unacknowledged suffix into a reopened index.
                Counts.LastError=Failure;
                Counts.Failed+=Outstanding;
                Queue.clear();
                Memory=Outstanding=0;
                Stop=true;
                return;
            }
            Counts.Published+=New;
            Counts.Duplicate+=Duplicates;
            Counts.Conflict+=Conflicts;
            Outstanding-=Batch.size();
            Memory-=Bytes;
        }
    }
}
