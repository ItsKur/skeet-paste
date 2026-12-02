#include "skeet/rage/resolver_diagnostics.hpp"
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#ifndef SKEET_DIAGNOSTIC_BUILD_ID
#define SKEET_DIAGNOSTIC_BUILD_ID "standalone-fixture"
#endif
namespace skeet::rage {
namespace {

// Shot-path stages are mirrored into a second, much larger file so the noisy
// per-tick stream can never rotate the only copy of a shot away. Producers pass
// already-formatted lines; the writer classifies on the stage token.
constexpr const char* kShotStages[] = {
    "FIRE", "RAY", "CLASSIFY", "HIT", "MISS", "HIT_INFERRED", "RETIRE",
    "RETIRE_CAUSE", "HITBOX", "GEOMETRY", "GEOMETRY_AVAILABLE", "BALLISTIC",
    "BALLISTIC_RESULT", "SNAPSHOT", "WEAPON_FIRE", "ORIGIN_RECAPTURE",
    "COMMAND_REMAP", "RESOLVER_NO_LEARN", "UNMATCHED", "PUBLICATION_REJECT",
    "SHOT_LATENCY", "PRED_FIRE", "RESOLVER_LEARN", "RESOLVER_UNLEARN",
    "SHOT_LAYER6",
    "AIRBORNE_ROLLBACK", "AIRBORNE_ROLLBACK_SHOT", "AIRBORNE_ROLLBACK_CANCEL",
    "LOCAL_DAMAGE_TAKEN", "RAGE_SHOT_POINT",
};

bool isShotStage(const char* line) noexcept {
    constexpr const char prefix[] = "[resolver-v2] ";
    constexpr auto prefixLength = sizeof(prefix) - 1;
    if (std::strncmp(line, prefix, prefixLength) != 0)
        return false;
    const char* stage = line + prefixLength;
    for (const char* candidate : kShotStages) {
        const auto length = std::strlen(candidate);
        if (std::strncmp(stage, candidate, length) == 0 && stage[length] == ' ')
            return true;
    }
    return false;
}

// Measured over 262k lines of a real session: these stages were 90% of the
// bytes and rotated every other record out of the 6x8 MiB window. The analysis
// stages (HORIZON, FIT_*, SELECTION_FORECAST, RESOLVER_HOLD, ...) are not here.
constexpr const char* kBulkStages[] = {
    "SELECTION_PLAN", "ATTACK_REQUEST", "ACK", "RECORD_SELECTED", "HISTORY",
    "COMMAND_SAVE", "COMMAND_COMMIT", "COMMAND_ENTER", "COMMAND_EXIT", "LAYER6",
    "RECORD_UPDATE", "RECORD_POSE", "CANDIDATE_WINDOW", "CANDIDATE_TICK",
    "CANDIDATES", "RECORD_REQUEST", "PREAMBLE", "OPPORTUNITY", "FIRING_RESULT",
};
std::atomic<bool> bulk_filter{false};

thread_local int context_command=0, context_target=0;
struct Transport {
    using Line=std::array<char,4096>;
    // Sequence-owned bounded MPMC slots. Producers can retire the oldest slot
    // when full; neither the writer nor another producer holds a capture lock.
    struct Slot {std::atomic<std::size_t> sequence{0};Line line{};};
    // 4096 slots (~16 MiB) rather than 1024: the smaller ring overflowed under
    // sustained per-tick load and overwrote the oldest queued evidence.
    static constexpr std::size_t kRingSlots=4096;
    static constexpr std::size_t kBatchSlots=1024;
    static constexpr int kDefaultSegments=6;
    static constexpr int kShotSegments=4;
    static constexpr long kShotLimit=64L*1024*1024;
    std::array<Slot,kRingSlots> ring{};
    std::array<Line,kBatchSlots> batch{};
    // Mirror staging buffer lives in static storage, not on the worker stack:
    // 1024 * 4 KiB is 4 MiB and overflows a 1 MiB thread stack (Wine).
    std::array<Line,kBatchSlots> shotBatch{};
    std::atomic<std::size_t> enqueue{0},dequeue{0};
    std::mutex mutex; // worker sleep/drain/lifecycle only, never a producer
    std::condition_variable wake,drained;
    std::thread worker;
    std::atomic<std::uint64_t> written{0},failed{0},dropped{0},overwritten{0},rotations{0},sequence{0},epoch{1},bytes{0};
    std::atomic<std::uint64_t> shot_written{0},shot_failed{0},shot_rotations{0},shot_bytes{0};
    std::atomic<bool> request{false},stopping{false},started{false};
    bool busy=false;
    std::array<char,1024> path{};
    std::array<char,1024> shotPath{};
    long limit=8L*1024*1024;
    int segments=kDefaultSegments;
    unsigned long long session=0;
    bool pop(Line* out) noexcept {
        auto pos=dequeue.load(std::memory_order_relaxed);
        for(int retry=0;retry<64;++retry) {
            auto& slot=ring[pos%ring.size()];
            const auto seq=slot.sequence.load(std::memory_order_acquire);
            const auto diff=std::bit_cast<std::intptr_t>(seq-(pos+1));
            if(diff==0) {
                if(dequeue.compare_exchange_weak(pos,pos+1,std::memory_order_relaxed)) {
                    if(out)*out=slot.line;
                    slot.sequence.store(pos+ring.size(),std::memory_order_release);return true;
                }
            } else if(diff<0) return false;
            else pos=dequeue.load(std::memory_order_relaxed);
        }
        return false;
    }
    bool push(const Line& line) noexcept {
        auto pos=enqueue.load(std::memory_order_relaxed);
        for(int retry=0;retry<64;++retry) {
            auto& slot=ring[pos%ring.size()];
            const auto seq=slot.sequence.load(std::memory_order_acquire);
            const auto diff=std::bit_cast<std::intptr_t>(seq-pos);
            if(diff==0) {
                if(enqueue.compare_exchange_weak(pos,pos+1,std::memory_order_relaxed)) {
                    slot.line=line;slot.sequence.store(pos+1,std::memory_order_release);return true;
                }
            } else if(diff<0) {
                if(!pop(nullptr))return false;
                overwritten.fetch_add(1);pos=enqueue.load(std::memory_order_relaxed);
            } else pos=enqueue.load(std::memory_order_relaxed);
        }
        return false;
    }
    // `keep` counts TOTAL files (active + rotated suffixes). path -> path.1 and
    // each older segment shifts up one, so keep=6 yields path plus .1..5.
    // A missing intermediate segment is tolerated (first rotation after an
    // upgrade); a failure to shift an existing one is not.
    static bool rotate(const char* active,int keep) noexcept {
        if(keep<=1) {
            std::remove(active);
            return true;
        }
        const int highest=keep-1;
        std::array<char,1100> oldest{};
        std::snprintf(oldest.data(),oldest.size(),"%s.%d",active,highest);
        std::remove(oldest.data());
        for(int index=highest-1;index>=1;--index) {
            std::array<char,1100> from{},to{};
            std::snprintf(from.data(),from.size(),"%s.%d",active,index);
            std::snprintf(to.data(),to.size(),"%s.%d",active,index+1);
            if(std::rename(from.data(),to.data())!=0) {
                auto* probe=std::fopen(from.data(),"rb");
                if(!probe)continue; // nothing there to shift
                std::fclose(probe);
                return false;
            }
        }
        std::array<char,1100> first{};
        std::snprintf(first.data(),first.size(),"%s.1",active);
        return std::rename(active,first.data())==0;
    }
    // Append preformatted lines to `file`, rotating first if that would exceed
    // `cap`. Returns bytes accepted (0 on any failure).
    static std::uint64_t appendLines(const char* file,const Line* lines,std::size_t count,
                                     long cap,int keep,std::atomic<std::uint64_t>& rotationsOut) noexcept {
        if(count==0)return 0;
        auto* f=std::fopen(file,"ab");
        if(!f)return 0;
        if(std::fseek(f,0,SEEK_END)!=0){std::fclose(f);return 0;}
        const long size=std::ftell(f);
        if(size>=cap) {
            std::fclose(f);
            if(!rotate(file,keep))return 0;
            rotationsOut.fetch_add(1);
            f=std::fopen(file,"ab");
            if(!f)return 0;
        }
        std::uint64_t accepted=0;
        bool ok=true;
        for(std::size_t i=0;i<count;++i) {
            const auto length=std::strlen(lines[i].data());
            if(length==0)continue;
            if(std::fwrite(lines[i].data(),1,length,f)!=length){ok=false;break;}
            accepted+=length;
        }
        if(std::fflush(f)!=0)ok=false;
        if(std::fclose(f)!=0)ok=false;
        return ok?accepted:0;
    }
    void write_batch(std::size_t n) noexcept {
        if(n==0)return;
        const auto pending=static_cast<std::uint64_t>(enqueue.load()-dequeue.load());
        const auto accepted=appendLines(path.data(),batch.data(),n,limit,segments,rotations);
        if(accepted==0)failed.fetch_add(n);
        else {written.fetch_add(n);bytes.fetch_add(accepted);}
        // The footer rides in its own append so a batch that exactly fills the
        // ring can never clobber it, and it always reports the final counters.
        std::array<Line,1> footer{};
        std::snprintf(footer[0].data(),footer[0].size(),
            "[resolver-v2] HEALTH session=%llu seq=%llu written=%llu failed=%llu dropped=%llu overwritten=%llu rotations=%llu pending=%llu segments=%d bytes=%llu shot_written=%llu shot_failed=%llu shot_rotations=%llu shot_bytes=%llu retention=%d_segments build=%s raw_ack=ACK_boundary remote_fakelag=unobservable\n",
            session,(unsigned long long)sequence.load(),(unsigned long long)written.load(),
            (unsigned long long)failed.load(),(unsigned long long)dropped.load(),
            (unsigned long long)overwritten.load(),(unsigned long long)rotations.load(),
            (unsigned long long)pending,segments,(unsigned long long)bytes.load(),
            (unsigned long long)shot_written.load(),(unsigned long long)shot_failed.load(),
            (unsigned long long)shot_rotations.load(),(unsigned long long)shot_bytes.load(),
            segments,SKEET_DIAGNOSTIC_BUILD_ID);
        if(appendLines(path.data(),footer.data(),1,limit,segments,rotations)==0)
            failed.fetch_add(1);
        // Mirror only the shot-path subset into its own larger file.
        if(shotPath[0]=='\0')return;
        std::size_t shotCount=0;
        for(std::size_t i=0;i<n && shotCount<shotBatch.size();++i)
            if(isShotStage(batch[i].data()))shotBatch[shotCount++]=batch[i];
        if(shotCount==0)return;
        const auto shotAccepted=appendLines(shotPath.data(),shotBatch.data(),shotCount,
                                            kShotLimit,kShotSegments,shot_rotations);
        if(shotAccepted==0)shot_failed.fetch_add(shotCount);
        else {shot_written.fetch_add(shotCount);shot_bytes.fetch_add(shotAccepted);}
    }
    void run() noexcept {
        std::unique_lock lock(mutex);
        for(;;) {
            wake.wait_for(lock,std::chrono::milliseconds(250),[&]{return request.load()||stopping.load();});
            request=false;busy=true;lock.unlock();
            std::size_t n=0;while(n<batch.size() && pop(&batch[n]))++n;
            if(n)write_batch(n);
            lock.lock();busy=false;drained.notify_all();
            if(enqueue.load()!=dequeue.load())request=true;
            if(stopping && enqueue.load()==dequeue.load())break;
        }
    }
    ~Transport(){if(worker.joinable()){stopping=true;wake.notify_one();worker.join();}}
};
Transport& transport(){static Transport t;return t;}

void deriveShotPath(const char* path,char* out,std::size_t capacity) noexcept {
    const char* slash=std::strrchr(path,'/');
    const char* backslash=std::strrchr(path,'\\');
    if(backslash && (!slash || backslash>slash))slash=backslash;
    const char* dot=std::strrchr(path,'.');
    const char* stemEnd=(dot && (!slash || dot>slash)) ? dot : path+std::strlen(path);
    const auto stemLength=static_cast<std::size_t>(stemEnd-path);
    const auto tailLength=std::strlen(stemEnd);
    if(stemLength+6+tailLength+1>capacity){out[0]='\0';return;}
    std::memcpy(out,path,stemLength);
    std::memcpy(out+stemLength,"-shots",6);
    std::memcpy(out+stemLength+6,stemEnd,tailLength+1);
}
}
DiagnosticContext::DiagnosticContext(int command,int target) noexcept
    :previous_command(context_command),previous_target(context_target){context_command=command;context_target=target;}
DiagnosticContext::~DiagnosticContext(){context_command=previous_command;context_target=previous_target;}
void diagnostic_start(const char* path,long limit,int segments) noexcept {
    try {
        auto& t=transport();std::lock_guard lock(t.mutex);
        if(t.started)return;
        std::snprintf(t.path.data(),t.path.size(),"%s",path);
        deriveShotPath(t.path.data(),t.shotPath.data(),t.shotPath.size());
        t.limit=limit>0?limit:8L*1024*1024;
        t.segments=segments>0?segments:Transport::kDefaultSegments;
        t.stopping=false;t.request=false;
        t.enqueue=0;t.dequeue=0;t.sequence=0;t.epoch=1;
        t.written=0;t.failed=0;t.dropped=0;t.overwritten=0;t.rotations=0;t.bytes=0;
        t.shot_written=0;t.shot_failed=0;t.shot_rotations=0;t.shot_bytes=0;
        for(std::size_t i=0;i<t.ring.size();++i)t.ring[i].sequence=i;
#ifdef _WIN32
        const auto pid=GetCurrentProcessId();
#else
        const auto pid=getpid();
#endif
        t.session=static_cast<unsigned long long>(std::chrono::system_clock::now().time_since_epoch().count()) ^ (static_cast<unsigned long long>(pid)<<32);
        t.worker=std::thread([&t]{t.run();});t.started=true;
    } catch(...){transport().failed.fetch_add(1);}
}
bool diagnostic_active() noexcept {
    auto& t=transport();
    return t.started.load(std::memory_order_acquire) && !t.stopping.load(std::memory_order_relaxed);
}
void diagnostic_set_bulk_filter(bool enabled) noexcept {bulk_filter.store(enabled,std::memory_order_relaxed);}
bool diagnostic_stage_is_bulk(const char* stage) noexcept {
    for(const char* candidate:kBulkStages)
        if(std::strcmp(stage,candidate)==0)return true;
    return false;
}
void diagnostic(const char* stage,bool trigger,const char* format,...) noexcept {
    auto& t=transport();
    if(!t.started || t.stopping){t.dropped.fetch_add(1);return;}
    // Filtered stages are not "dropped" (that counter means lost evidence) and
    // skip formatting entirely, so a filtered session is also cheaper per tick.
    if(!trigger && bulk_filter.load(std::memory_order_relaxed) && diagnostic_stage_is_bulk(stage))return;
    const auto seq=t.sequence.fetch_add(1)+1;
    if(std::strcmp(stage,"RESET")==0)t.epoch.fetch_add(1);
    Transport::Line detail{},line{};
    va_list args;va_start(args,format);
    const int len=std::vsnprintf(detail.data(),detail.size(),format,args);va_end(args);
    if(len<0 || std::size_t(len)>=detail.size()){t.dropped.fetch_add(1);return;}
    const int result=std::snprintf(line.data(),line.size(),"[resolver-v2] %s session=%llu epoch=%llu seq=%llu ctx_cmd=%d ctx_target=%d %s\n",stage,t.session,(unsigned long long)t.epoch.load(),(unsigned long long)seq,context_command,context_target,detail.data());
    if(result<0 || std::size_t(result)>=line.size() || !t.push(line)){t.dropped.fetch_add(1);return;}
    if(trigger){t.request=true;t.wake.notify_one();}
}
DiagnosticHealth diagnostic_health() noexcept {
    auto& t=transport();
    return {t.written.load(),t.failed.load(),t.dropped.load(),t.overwritten.load(),t.rotations.load(),
            static_cast<std::uint64_t>(t.enqueue.load()-t.dequeue.load()),
            static_cast<std::uint64_t>(t.segments),t.bytes.load(),
            t.shot_written.load(),t.shot_failed.load(),t.shot_rotations.load(),t.shot_bytes.load()};
}
void diagnostic_flush() noexcept {
    auto& t=transport();if(!t.started)return;
    std::unique_lock lock(t.mutex);t.request=true;t.wake.notify_one();
    t.drained.wait(lock,[&]{return t.enqueue.load()==t.dequeue.load()&&!t.busy&&!t.request;});
}
void diagnostic_stop() noexcept {
    auto& t=transport();if(!t.started)return;
    t.stopping=true;t.wake.notify_one();
    if(t.worker.joinable())t.worker.join();t.started=false;
}
}
