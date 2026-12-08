#include "NL/MemAlloc.h"
#include "platform/game_allocation_ownership.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdexcept>
#include <utility>

namespace {
thread_local int budget = -1;
unsigned live = 0, checks = 0;
void Check(bool value, const char* message) { ++checks; if (!value) throw std::runtime_error(message); }
template<class Error, class Action> void Reject(Action action) {
    ++checks; try { action(); } catch (const Error&) { return; }
    throw std::runtime_error("Unsupported graphics metadata operation succeeded");
}
template<class Action> void RejectMessage(Action action, const char* expected) {
    ++checks;
    try { action(); }
    catch (const std::invalid_argument& e) {
        Check(std::strcmp(e.what(),expected)==0,"Graphics metadata rejection order/text changed");
        return;
    }
    throw std::runtime_error("Unsupported graphics metadata operation succeeded");
}
void Word(unsigned char* p, std::uint32_t value) {
    p[0]=value>>24; p[1]=value>>16; p[2]=value>>8; p[3]=value;
}
}
// Genuine host CRT boundary with test-only host metadata OOM injection.
extern "C" void* ChargedNativeMetadataAllocate(std::size_t bytes) {
    if (budget == 0) throw std::bad_alloc();
    if (budget > 0) --budget;
    auto* p = ::operator new(bytes); ++live; return p;
}
extern "C" void ChargedNativeMetadataRelease(void* p) noexcept {
    if (p) { --live; ::operator delete(p); }
}

namespace {
void IntervalQueryCases() {
    using namespace mscharged::platform;
    alignas(64) std::array<std::byte,32768> arena{};
    MemoryAllocator pool{}; pool.Initialize(arena.data(),arena.size());
    const auto free=pool.TotalFreeMemory();
    auto* raw=static_cast<unsigned char*>(pool.Allocate(16384,32,false));
    Check(reinterpret_cast<std::uintptr_t>(raw)>UINT32_MAX,"Interval fixture lacks native pointer-width coverage");
    { GameByteWriteReservation write(raw,16384); std::memset(raw,0x5d,16384);
      write.Complete(GameByteDomain::WiiSerialized); }
    std::array<GameGraphicsStorageSpan,24> original{};
    for (unsigned i=0;i<original.size();++i) {
        GameGraphicsStorageReservation reserve(48); reserve.Commit(raw+64+i*128);
        Check(FindGameGraphicsStorage(raw+64+i*128,48,original[i]),"Interval storage registration missing");
    }
    struct Range { std::size_t offset,bytes; };
    const Range ranges[]={
        {0,32},{16,48},{16,49},{64,48},{64,96},{64,144},
        {65,47},{112,80},{113,80},{63,49},{63,48},{64,49},
        {64,3072},{3060,64},{3055,1},{3056,1},{0,8192},
    };
    std::array<unsigned char,16384> snapshot{};
    std::memcpy(snapshot.data(),raw,snapshot.size());
    for (const auto range:ranges) {
        // Independent full-scan half-open interval oracle over authored extents.
        // It exercises real registry APIs; it does not reproduce their lookup.
        bool cuts=false;
        for (unsigned i=0;i<original.size();++i) {
            const auto begin=std::size_t(64+i*128), end=begin+48;
            const bool meets=begin<range.offset+range.bytes && range.offset<end;
            const bool inside=range.offset<=begin && end<=range.offset+range.bytes;
            if (meets && !inside) cuts=true;
        }
        GameGraphicsRetirementReservation rewind;
        const auto before=live;
        budget=0;
        if (cuts) RejectMessage([&]{rewind.CommitRewind(raw+range.offset,range.bytes);},
            "Graphics rewind cuts through a live source suballocation");
        else rewind.CommitRewind(raw+range.offset,range.bytes);
        budget=-1;
        Check(live<=before,"Rewind allocated metadata after reservation");
        Check(std::memcmp(raw,snapshot.data(),snapshot.size())==0,"Rewind/rejection changed source bytes");
        for (unsigned i=0;i<original.size();++i) {
            GameGraphicsStorageSpan now{};
            Check(FindGameGraphicsStorage(raw+64+i*128,48,now)
                && now.base==original[i].base && now.bytes==original[i].bytes
                && now.incarnation==original[i].incarnation,
                "Rewind/rejection retired or revived a storage incarnation");
        }
    }
    {
        // Preserve the existing repeated-publication quirk. A partial raw
        // rewrite leaves native prefix/suffix nodes; repeated End expands the
        // prefix over them. Do not use global ByteSpans disjointness here.
        GameGraphicsStorageReservation prior(128); prior.Commit(raw+4096);
        PublishGameGraphicsNativeBytes(raw+4096,raw+4192);
        { GameByteWriteReservation partial(raw+4128,32); std::memset(raw+4128,0x71,32);
          partial.Complete(GameByteDomain::WiiSerialized); }
        budget=0; PublishGameGraphicsNativeBytes(raw+4096,raw+4224); budget=-1;
        Check(FindGameByteDomain(raw+4096,128)==GameByteDomain::NativePayload
            && FindGameByteDomain(raw+4128,32)==GameByteDomain::WiiSerialized
            && ResolveGameGraphicsArray(raw+4096).bytes==128
            && ResolveGameGraphicsArray(raw+4128).bytes==32,
            "Repeated publication after partial raw rewrite changed existing domains");
        GameGraphicsStorageReservation fresh(64); fresh.Commit(raw+4352);
        budget=0; PublishGameGraphicsNativeBytes(raw+4352,raw+4416); budget=-1;
        Check(ResolveGameGraphicsArray(raw+4352).bytes==64,
            "Overlapping completed spans in another child rejected a fresh native writer");

        GameGraphicsStorageReservation middle(64); middle.Commit(raw+4608);
        { GameByteWriteReservation partial(raw+4624,16); std::memset(raw+4624,0x72,16);
          partial.Complete(GameByteDomain::WiiSerialized); }
        const auto before=live;
        budget=0;
        RejectMessage([&]{PublishGameGraphicsNativeBytes(raw+4608,raw+4656);},
            "Native stream publication overlaps another completed producer");
        budget=-1;
        Check(live==before && FindGameByteDomain(raw+4624,16)==GameByteDomain::WiiSerialized,
            "Rejected first publication consumed its reserved node or changed raw domains");
        budget=0; PublishGameGraphicsNativeBytes(raw+4608,raw+4624); budget=-1;
        Check(ResolveGameGraphicsArray(raw+4608).bytes==16,
            "Adjacent raw producer falsely rejected a shorter native publication");

        GameGraphicsStorageReservation sameBase(64); sameBase.Commit(raw+4864);
        { GameByteWriteReservation partial(raw+4864,16); partial.Complete(GameByteDomain::WiiSerialized); }
        budget=0;
        RejectMessage([&]{PublishGameGraphicsNativeBytes(raw+4864,raw+4880);},
            "Native stream publication overlaps another completed producer");
        budget=-1;
        Check(FindGameByteDomain(raw+4864,16)==GameByteDomain::WiiSerialized,
            "Same-base publication rejection invalidated its raw producer");

        GameGraphicsStorageReservation active(64); active.Commit(raw+5120);
        { GameByteWriteReservation pending(raw+5128,16);
          budget=0;
          RejectMessage([&]{PublishGameGraphicsNativeBytes(raw+5120,raw+5152);},
              "Native stream overlaps an unfinished source byte producer");
          budget=-1; }
        budget=0; PublishGameGraphicsNativeBytes(raw+5120,raw+5152); budget=-1;
        Check(ResolveGameGraphicsArray(raw+5120).bytes==32,
            "Cancelled producer prevented a genuine first native publication");
        RejectMessage([&]{PublishGameGraphicsNativeBytes(raw+5120,raw+5185);},
            "Native stream exceeds its exact source suballocation");
    }
    GameGraphicsRetirementReservation retire;
    budget=0; retire.Commit(raw,16384); budget=-1;
    GameGraphicsStorageSpan missing{};
    Check(!FindGameGraphicsStorage(raw+64,1,missing)
        && !FindGameGraphicsStorage(raw+4352,1,missing),"Whole retirement retained source storage");
    pool.Free(raw);
    Check(pool.TotalFreeMemory()==free,"Interval queries changed the original allocator lifecycle");
}
}

namespace {
void HeapMetadataQueryCases() {
    using namespace mscharged::platform;
    const auto startLive=live;
    alignas(64) std::array<std::byte,65536> arena{};
    MemoryAllocator pool{};pool.Initialize(arena.data(),arena.size());
    const auto initialFree=pool.TotalFreeMemory();
    std::array<void*,48> unrelated{};
    for(unsigned i=0;i<16;++i)unrelated[i]=pool.Allocate(128,32,false);
    auto* first=static_cast<unsigned char*>(pool.Allocate(8192,32,false));
    for(unsigned i=16;i<32;++i)unrelated[i]=pool.Allocate(128,32,false);
    auto* second=static_cast<unsigned char*>(pool.Allocate(2048,32,false));
    for(unsigned i=32;i<48;++i)unrelated[i]=pool.Allocate(128,32,false);
    std::memset(first,0x5a,8192);std::memset(second,0xa5,2048);
    const auto allocatedLive=live;
    GameHeapMetadataSpan span{};
    // Failed reservation and owner publication must not introduce a header,
    // retain a host allocation, or change original source memory.
    for(int quota=0;quota<3;++quota) {
        budget=quota;
        Reject<std::bad_alloc>([&]{GameHeapMetadataReservation fail(first+64,4096,96);});
        budget=-1;
        Check(live==allocatedLive && !FindGameHeapMetadataSource(first+64,1,span),
              "MEM reservation OOM published or leaked a heap");
    }
    void *outer{},*child{},*other{};
    {
        GameHeapMetadataReservation reserve(first+64,4096,96);outer=reserve.Data();
        const auto pendingLive=live;
        Reject<std::invalid_argument>([&]{reserve.Commit(first);});
        Check(live==pendingLive && !FindGameHeapMetadata(outer,span),
              "Foreign MEM owner rejection consumed/published its reservation");
        budget=0;
        Reject<std::bad_alloc>([&]{reserve.Commit(outer);});
        budget=-1;
        Check(live==pendingLive && !FindGameHeapMetadata(outer,span)
            && !FindGameHeapMetadataSource(first+64,1,span),
              "MEM owner-index OOM left a visible or consumed heap");
        reserve.Commit(outer);
    }
    // Register a later allocation before the nested header. Queries must still
    // choose the genuine address/extent, not registration or CRT address order.
    {
        GameHeapMetadataReservation reserve(second+64,1024,64);other=reserve.Data();reserve.Commit(other);
    }
    {
        GameHeapMetadataReservation reserve(first+576,512,80);child=reserve.Data();reserve.Commit(child);
    }
    const auto stableLive=live;
    budget=0;
    Check(FindGameHeapMetadata(outer,span) && span.data==outer && span.source==first+64
          && span.source_bytes==4096 && span.bytes==96 && span.allocation.base==first,
          "Sparse MEM exact-owner lookup lost its source incarnation");
    Check(FindGameHeapMetadata(other,span) && span.data==other && span.allocation.base==second,
          "Sparse MEM lookup skipped a second original allocation");
    Check(FindGameHeapMetadataNative(static_cast<unsigned char*>(child)+79,1,span)
          && span.data==child && span.source==first+576,
          "Native MEM interior lookup did not select its full-width header");
    Check(!FindGameHeapMetadataNative(static_cast<unsigned char*>(child)+79,2,span),
          "Native MEM query crossing its header found unrelated storage");
    Check(FindGameHeapMetadataSource(first+576,512,span) && span.data==child,
          "Nested source MEM query failed to select the shortest live region");
    RejectMessage([&]{FindGameHeapMetadataSource(first+1080,16,span);},
                  "MEM metadata query leaves its exact logical heap");
    Check(FindGameHeapMetadataSource(first+1088,1,span) && span.data==outer,
          "Adjacent source MEM query retained the preceding child");
    Check(!FindGameHeapMetadata(reinterpret_cast<const void*>(1),span)
          && !FindGameHeapMetadataSource(second+1600,1,span)
          && !FindGameHeapMetadataNative(nullptr,1,span)
          && !FindGameHeapMetadataSource(first+64,0,span),
          "Unknown or empty MEM query invented ownership");
    ValidateGameHeapMetadataRangeRetirement(outer,first+64,128);
    Reject<std::logic_error>([&]{ValidateGameHeapMetadataRetirement(outer);});
    Reject<std::logic_error>([&]{ValidateGameHeapMetadataRangeRetirement(outer,first+560,32);});
    Reject<std::logic_error>([&]{RetireGameHeapMetadata(outer);});
    budget=-1;
    Check(live==stableLive,"Read-only MEM query/validation allocated or retired metadata");
    // Exact source duplicates and equal-width crossings cannot establish a
    // tie. Rejection must leave both nested candidates and every byte intact.
    for(const auto range: {std::pair<std::size_t,std::size_t>{64,4096}, {800,512}, {32,5000}}) {
        GameHeapMetadataReservation conflict(first+range.first,range.second,48);
        const auto before=live;
        RejectMessage([&]{conflict.Commit(conflict.Data());},
                      "MEM metadata regions overlap or replace live child heaps");
        Check(live==before && FindGameHeapMetadataSource(first+600,1,span) && span.data==child,
              "Rejected overlapping MEM header changed existing ownership");
    }
    // A reserved but unpublished header cannot outlive/reuse the allocation
    // incarnation it captured. Failed commit does not leave a spare live owner.
    {
        auto* temporary=static_cast<unsigned char*>(pool.Allocate(1024,32,false));
        GameHeapMetadataReservation stale(temporary+64,512,48);
        pool.Free(temporary);
        auto* reused=pool.Allocate(1024,32,false);
        RejectMessage([&]{stale.Commit(stale.Data());},"MEM metadata source was retired or reused");
        Check(!FindGameHeapMetadata(stale.Data(),span),"Stale MEM reservation became a visible owner");
        pool.Free(reused);
    }
    budget=0;
    RetireGameHeapMetadata(child);
    Check(!FindGameHeapMetadata(child,span) && !FindGameHeapMetadataNative(child,1,span)
          && FindGameHeapMetadataSource(first+600,1,span) && span.data==outer,
          "Nested MEM retirement retained a header or lost its genuine parent");
    RetireGameHeapMetadata(outer);
    Check(!FindGameHeapMetadata(outer,span) && !FindGameHeapMetadataSource(first+64,1,span)
          && FindGameHeapMetadata(other,span) && span.data==other,
          "Last MEM header retirement retained its owner or retired another owner");
    RetireGameHeapMetadata(other);
    budget=-1;
    Check(std::all_of(first,first+8192,[](unsigned char byte){return byte==0x5a;}),
          "MEM metadata traversal mutated source bytes");
    Check(std::all_of(second,second+2048,[](unsigned char byte){return byte==0xa5;}),
          "MEM metadata traversal mutated another source");
    pool.Free(first);pool.Free(second);
    for(auto* address:unrelated)pool.Free(address);
    Check(pool.TotalFreeMemory()==initialFree && live==startLive,
          "Sparse MEM ownership/lifetime cases leaked source or host storage");
}
}

int main() {
    using namespace mscharged::platform;
    try {
        const auto beforeIntervals=live;
        IntervalQueryCases();
        HeapMetadataQueryCases();
        Check(live==beforeIntervals,"Interval fixture retained host metadata after source retirement");
        alignas(64) std::array<std::byte,16384> arena{};
        MemoryAllocator pool{}; pool.Initialize(arena.data(),arena.size());
        const auto free = pool.TotalFreeMemory();
        auto* raw=static_cast<unsigned char*>(pool.Allocate(4096,32,false));
        GameAllocationSpan allocation{};
        Check(FindGameAllocationSpan(raw,4096,allocation) && allocation.owner==&pool,
              "Actual original backing allocation missing");
        Check(reinterpret_cast<std::uintptr_t>(raw)>UINT32_MAX,"No native pointer-width coverage");
        GameByteWriteReservation original(raw,4096);
        std::memset(raw,0xA5,4096); original.Complete(GameByteDomain::WiiSerialized); original.Reset();

        const auto stableLive=live;
        for (int quota=0;quota<4;++quota) {
            budget=quota;
            Reject<std::bad_alloc>([&]{GameGraphicsStorageReservation pending(12);});
            budget=-1;
            Check(live==stableLive,"Failed storage reservation leaked metadata");
            Check(FindGameByteDomain(raw+64,12)==GameByteDomain::WiiSerialized,
                  "Failed storage reservation invalidated untouched source bytes");
        }
        GameGraphicsStorageReservation reserve(12);
        budget=0; reserve.Commit(raw+64); budget=-1;
        GameGraphicsStorageSpan a{};
        Check(FindGameGraphicsStorage(raw+64,12,a) && a.base==raw+64 && a.bytes==12
              && a.allocation.base==raw && a.allocation.owner==&pool,
              "Graphics storage invented an independent allocation owner");
        Check(FindGameAllocationOwner(raw+64)==nullptr,"GL suballocation became a freeable MemoryAllocator block");
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+64);});
        Reject<std::invalid_argument>([&]{FindGameGraphicsStorage(raw+72,5,a);});
        Reject<std::invalid_argument>([&]{GameByteWriteReservation crossing(raw+72,5);});
        Reject<std::invalid_argument>([&]{GameByteWriteReservation crossing(raw+63,2);});
        Check(FindGameByteDomain(raw,64)==GameByteDomain::WiiSerialized
              && FindGameByteDomain(raw+76,4020)==GameByteDomain::WiiSerialized,
              "Registration failed to preserve unaffected logical raw domains");
        const float values[3]={-0.0f,1.25f,-73.5f}; std::memcpy(raw+64,values,sizeof(values));
        budget=0; PublishGameGraphicsNativeBytes(raw+64,raw+76); budget=-1;
        auto array=ResolveGameGraphicsArray(raw+64);
        const std::uint16_t one=1; const bool nativeLE=*reinterpret_cast<const unsigned char*>(&one)==1;
        Check(array.bytes==12 && array.little_endian==nativeLE && array.storage.incarnation==a.incarnation,
              "Native extent/endian was not proven from source storage/producer");
        Check(ResolveGameGraphicsArray(raw+68).bytes==8,"Interior array used guessed count/outer extent");
        Check(!std::memcmp(array.data,values,sizeof(values)),"Native source scalar representation changed");
        budget=0; PublishGameGraphicsNativeBytes(raw+64,raw+76); budget=-1;
        Check(ResolveGameGraphicsArray(raw+64).bytes==12,"Original repeated End was rejected");

        GameGraphicsStorageReservation rawStorage(36); rawStorage.Commit(raw+128);
        GameByteWriteReservation rawWrite(raw+128,36); for(unsigned i=0;i<9;++i)Word(raw+128+i*4,0x3F800000+i);
        budget=0; rawWrite.Complete(GameByteDomain::WiiSerialized); rawWrite.Reset(); budget=-1;
        Check(ResolveGameGraphicsArray(raw+128).bytes==36 && !ResolveGameGraphicsArray(raw+128).little_endian,
              "Actual raw producer was treated as blanket native endian");
        {
            GameByteWriteReservation header(raw+128,8); const std::uint32_t h[2]={7,0};
            std::memcpy(raw+128,h,8); header.Complete(GameByteDomain::NativeHeader);
        }
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+128);});
        Check(ResolveGameGraphicsArray(raw+136).bytes==28 && !ResolveGameGraphicsArray(raw+136).little_endian,
              "Mixed native header changed unconverted raw payload domain");

        GameGraphicsStorageReservation shortStorage(48); shortStorage.Commit(raw+256);
        std::memcpy(raw+256,values,sizeof(values)); PublishGameGraphicsNativeBytes(raw+256,raw+268);
        Check(ResolveGameGraphicsArray(raw+256).bytes==12,"Partial source stream invented full allocation completion");
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+268);});
        std::memcpy(raw+268,values,sizeof(values));
        budget=0; PublishGameGraphicsNativeBytes(raw+256,raw+280); budget=-1;
        Check(ResolveGameGraphicsArray(raw+256).bytes==24,"Continued original source cursor was forbidden");
        GameGraphicsStorageSpan old{};Check(FindGameGraphicsStorage(raw+256,48,old),"Short storage missing");
        GameByteWriteReservation stale(raw+256,48);
        GameGraphicsRetirementReservation rewind;
        budget=0;rewind.Commit(raw+256,48);budget=-1;
        Check(!FindGameGraphicsStorage(raw+256,1,a),"Rewind kept source storage lifetime alive");
        Reject<std::invalid_argument>([&]{stale.Complete(GameByteDomain::WiiSerialized);});
        GameGraphicsStorageReservation reused(48);reused.Commit(raw+256);
        Check(FindGameGraphicsStorage(raw+256,48,a) && a.incarnation!=old.incarnation,
              "Source address reuse revived the old storage incarnation");
        GameByteWriteReservation newWrite(raw+256,48);
        stale.Reset();std::memset(raw+256,0x19,48);newWrite.Complete(GameByteDomain::WiiSerialized);newWrite.Reset();
        Check(ResolveGameGraphicsArray(raw+256).bytes==48,"Old token cleanup invalidated the new source producer");

        // Parsed RLG views share one completed source vertex chunk. Bounds
        // preserve its owner/endian while excluding following packet streams.
        GameGraphicsStorageReservation parsedStorage(128); parsedStorage.Commit(raw+512);
        GameByteWriteReservation parsedWrite(raw+512,128); std::memset(raw+512,0x41,128);
        parsedWrite.Complete(GameByteDomain::WiiSerialized); parsedWrite.Reset();
        GameGraphicsStorageSpan parsedOwner{};
        Check(FindGameGraphicsStorage(raw+512,128,parsedOwner),"Parsed source storage missing");
        RegisterGameGraphicsArray(raw+512,24); RegisterGameGraphicsArray(raw+536,24);
        Check(ResolveGameGraphicsArray(raw+512).bytes==24 && !ResolveGameGraphicsArray(raw+512).little_endian,
              "RLG array includes following streams or changes wire domain");
        Check(ResolveGameGraphicsArray(raw+520).bytes==16,"Interior parsed array loses original byte offset");
        const auto beforeDuplicate=live;budget=0;RegisterGameGraphicsArray(raw+512,24);budget=-1;
        Check(live==beforeDuplicate,"Exact shared array alias allocates metadata");
        budget=0;Reject<std::bad_alloc>([&]{RegisterGameGraphicsArray(raw+560,24);});budget=-1;
        Check(live==beforeDuplicate && ResolveGameGraphicsArray(raw+512).bytes==24,
              "Array metadata OOM leaks or changes existing source extent");
        Reject<std::invalid_argument>([&]{RegisterGameGraphicsArray(raw+632,16);});
        RegisterGameGraphicsArray(raw+520,24); RegisterGameGraphicsArray(raw+512,32);
        Check(ResolveGameGraphicsArray(raw+512).bytes==32 && ResolveGameGraphicsArray(raw+520).bytes==24
              && ResolveGameGraphicsArray(raw+524).bytes==20 && ResolveGameGraphicsArray(raw+536).bytes==24,
              "Shared/interleaved authored aliases reject or truncate valid source reads");
        GameByteWriteReservation freshRaw(raw+512,128);
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+512);});
        std::memset(raw+512,0x42,128);freshRaw.Complete(GameByteDomain::WiiSerialized);freshRaw.Reset();
        Check(ResolveGameGraphicsArray(raw+512).bytes==128,"Old asset bounds clamp a new raw producer");
        RegisterGameGraphicsArray(raw+512,16);
        Check(ResolveGameGraphicsArray(raw+512).bytes==16 && ResolveGameGraphicsArray(raw+528).bytes==112,
              "New logical tag inherits stale neighboring source bounds");
        GameByteWriteReservation converted(raw+512,128);
        std::memset(raw+512,0x43,128);converted.Complete(GameByteDomain::NativePayload);converted.Reset();
        Check(ResolveGameGraphicsArray(raw+512).bytes==128 && ResolveGameGraphicsArray(raw+512).little_endian==nativeLE,
              "Old wire-domain bound survives native conversion");
        RegisterGameGraphicsArray(raw+512,40);
        Check(ResolveGameGraphicsArray(raw+512).bytes==40,"Native domain cannot register its actual source view");
        GameByteWriteReservation replacedPart(raw+528,16);
        std::memset(raw+528,0x44,16);replacedPart.Complete(GameByteDomain::WiiSerialized);replacedPart.Reset();
        Check(ResolveGameGraphicsArray(raw+512).bytes==16 && ResolveGameGraphicsArray(raw+528).bytes==16,
              "Partial source rewrite crosses completed logical origins");
        RegisterGameGraphicsArray(raw+528,8);
        Check(ResolveGameGraphicsArray(raw+528).bytes==8,"Fresh partial source origin cannot register exact bytes");
        GameGraphicsRetirementReservation retireParsed;retireParsed.Commit(raw+512,128);
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+512);});
        GameGraphicsStorageReservation recycledParsed(128);recycledParsed.Commit(raw+512);
        GameByteWriteReservation recycledWrite(raw+512,128);std::memset(raw+512,0x45,128);
        recycledWrite.Complete(GameByteDomain::WiiSerialized);recycledWrite.Reset();
        GameGraphicsStorageSpan recycledOwner{};Check(FindGameGraphicsStorage(raw+512,128,recycledOwner)
            && recycledOwner.incarnation!=parsedOwner.incarnation && ResolveGameGraphicsArray(raw+512).bytes==128,
            "Reused graphics storage revives old parsed-array bounds");
        // The same producer's in-place rewrite of its complete serialized extent
        // (RLG weight/bone-index reordering) keeps the bounds registered for it.
        RegisterGameGraphicsArray(raw+512,24); RegisterGameGraphicsArray(raw+536,24);
        Reject<std::invalid_argument>([&]{GameByteWriteReservation partial(raw+512,64,GameByteInPlaceRewrite{});});
        Reject<std::invalid_argument>([&]{GameByteWriteReservation offset(raw+520,120,GameByteInPlaceRewrite{});});
        Check(FindGameByteDomain(raw+512,128)==GameByteDomain::WiiSerialized && ResolveGameGraphicsArray(raw+512).bytes==24,
              "Rejected in-place rewrite changed the serialized producer");
        GameByteWriteReservation inPlace(raw+512,128,GameByteInPlaceRewrite{});
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+512);});
        std::memset(raw+512,0x46,128);inPlace.Complete(GameByteDomain::WiiSerialized);inPlace.Reset();
        Check(ResolveGameGraphicsArray(raw+512).bytes==24 && ResolveGameGraphicsArray(raw+536).bytes==24
              && !ResolveGameGraphicsArray(raw+512).little_endian,
              "In-place weight rewrite dropped its own authored array bounds");
        GameByteWriteReservation plainRewrite(raw+512,128);std::memset(raw+512,0x47,128);
        plainRewrite.Complete(GameByteDomain::WiiSerialized);plainRewrite.Reset();
        Check(ResolveGameGraphicsArray(raw+512).bytes==128,"A plain rewrite inherited old producer bounds");
        GameByteWriteReservation nativeCopy(raw+512,128);std::memset(raw+512,0x48,128);
        nativeCopy.Complete(GameByteDomain::NativePayload);nativeCopy.Reset();
        Reject<std::invalid_argument>([&]{GameByteWriteReservation native(raw+512,128,GameByteInPlaceRewrite{});});
        Check(FindGameByteDomain(raw+512,128)==GameByteDomain::NativePayload,
              "Rejected native-domain in-place rewrite changed the producer");
        RegisterGameGraphicsArray(nullptr,0); // Original zero-size source request stays neutral.

        // Retirement allocates no metadata, even when it must split one raw
        // logical origin into two unaffected pieces around the source rewind.
        GameByteWriteReservation restore(raw+1024,512);std::memset(raw+1024,0xCD,512);
        restore.Complete(GameByteDomain::WiiSerialized);restore.Reset();
        GameGraphicsRetirementReservation middle;
        budget=0;middle.Commit(raw+1152,128);budget=-1;
        Check(FindGameByteDomain(raw+1024,128)==GameByteDomain::WiiSerialized
              && FindGameByteDomain(raw+1280,256)==GameByteDomain::WiiSerialized,
              "Partial rewind dropped the unaffected other source bytes");
        GameCompletedSpan complete{};
        Check(!FindGameCompletedSpan(raw+1152,1,complete),"Retired hole remained completed");
        Reject<std::invalid_argument>([&]{GameGraphicsRetirementReservation partial;partial.Commit(raw+65,1);});
        Check(ResolveGameGraphicsArray(raw+64).bytes==12,"Rejected partial rewind mutated valid source storage");

        // An original pool rewind only moves the pool top. DrawableNetMesh's
        // second pass allocates writer storage, rewinds, then fills/draws it.
        GameGraphicsStorageReservation writerStorage(48); writerStorage.Commit(raw+3200);
        GameGraphicsStorageSpan writer{};
        Check(FindGameGraphicsStorage(raw+3200,48,writer),"Writer storage missing");
        GameByteWriteReservation unfinished(raw+3200,48);
        GameGraphicsRetirementReservation poolRewind;
        budget=0; poolRewind.CommitRewind(raw+3200,256); budget=-1;
        GameGraphicsStorageSpan kept{};
        Check(FindGameGraphicsStorage(raw+3200,48,kept) && kept.incarnation==writer.incarnation,
              "Pool rewind ended storage the original writer still fills");
        Reject<std::invalid_argument>([&]{unfinished.Complete(GameByteDomain::WiiSerialized);});
        unfinished.Reset();
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+3200);});
        std::memcpy(raw+3200,values,sizeof(values));
        budget=0; PublishGameGraphicsNativeBytes(raw+3200,raw+3212); budget=-1;
        Check(ResolveGameGraphicsArray(raw+3200).bytes==12
              && ResolveGameGraphicsArray(raw+3200).storage.incarnation==writer.incarnation,
              "Rewound writer storage could not be published and drawn");
        // The pool's next allocation over it evicts the record and its stale bytes.
        GameGraphicsStorageReservation reusedWriter(24); reusedWriter.Commit(raw+3200);
        GameGraphicsStorageSpan fresh{};
        Check(FindGameGraphicsStorage(raw+3200,24,fresh) && fresh.incarnation!=writer.incarnation
              && !FindGameGraphicsStorage(raw+3232,4,a),
              "Pool reuse kept the rewound storage record");
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+3200);});
        Reject<std::invalid_argument>([&]{GameGraphicsStorageReservation overlap(8); overlap.Commit(raw+3216);});
        GameGraphicsStorageReservation tail(16); tail.Commit(raw+3328);
        GameGraphicsRetirementReservation tailRewind; tailRewind.CommitRewind(raw+3328,64);
        GameGraphicsStorageReservation spanning(48); spanning.Commit(raw+3312);
        Check(FindGameGraphicsStorage(raw+3312,48,a) && a.base==raw+3312,
              "Reuse starting before rewound storage did not evict it");
        Reject<std::invalid_argument>([&]{GameGraphicsRetirementReservation cut; cut.CommitRewind(raw+3320,8);});
        Check(FindGameGraphicsStorage(raw+3312,48,a),"Rejected rewind mutated live storage");

        GameGraphicsStorageReservation nestedStorage(1024);nestedStorage.Commit(raw+2048);
        std::memset(raw+2048,0x33,1024);PublishGameGraphicsNativeBytes(raw+2048,raw+3072);
        MemoryAllocator child{};child.Initialize(raw+2304,256);auto* leaf=child.Allocate(32,8,false);
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+2048);});
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(leaf);});
        child.Free(leaf);
        Check(ResolveGameGraphicsArray(raw+2048).bytes==1024,"Source nested-free did not restore actual outer storage query");

        const auto beforeZero=live;GameGraphicsStorageReservation zero(0);zero.Commit(nullptr);
        Check(live==beforeZero,"Zero request invented a positive storage allocation");
        Check(!FindGameGraphicsStorage(raw,0,a),"Zero-byte query invented storage readiness");
        unsigned char stack[16]{};Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(stack);});
        pool.Free(raw);
        Check(!FindGameGraphicsStorage(raw+64,1,a),"True backing free retained GL suballocation records");
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(raw+64);});
        Check(pool.TotalFreeMemory()==free,"Metadata changed original allocation/free algorithms");

        // Live native MEM headers still reject frees of their source backing,
        // including an outer allocation around the owning record; unrelated
        // frees and frees after retirement remain unaffected.
        auto* host=static_cast<unsigned char*>(pool.Allocate(2048,32,false));
        auto* other=static_cast<unsigned char*>(pool.Allocate(256,32,false));
        auto* spare=static_cast<unsigned char*>(pool.Allocate(256,32,false));
        MemoryAllocator inner{};inner.Initialize(host+1024,1024);
        auto* nested=static_cast<unsigned char*>(inner.Allocate(512,32,false));
        GameHeapMetadataReservation heap(host+64,512,64);void* heapOwner=heap.Data();heap.Commit(heapOwner);
        GameHeapMetadataReservation nestedHeap(nested+64,256,64);void* nestedOwner=nestedHeap.Data();
        nestedHeap.Commit(nestedOwner);
        Reject<std::logic_error>([&]{pool.Free(host);});
        Reject<std::logic_error>([&]{inner.Free(nested);});
        pool.Free(other);
        Check(FindGameAllocationOwner(host)==&pool,"Rejected free released the owning allocation record");
        RetireGameHeapMetadata(nestedOwner);
        inner.Free(nested);
        Reject<std::logic_error>([&]{pool.Free(host);});
        RetireGameHeapMetadata(heapOwner);
        pool.Free(spare);pool.Free(host);
        Check(pool.TotalFreeMemory()==free,"MEM metadata checks changed the original free algorithm");

        // Fast-path flat frame pool tracking (glplatFrameAlloc replacement):
        auto* frameBlock=static_cast<unsigned char*>(pool.Allocate(4096,32,false));
        RegisterGameGraphicsFramePool(0,frameBlock,frameBlock+2048,2048);
        CommitGameGraphicsFrameAlloc(0,frameBlock+64,256);
        CommitGameGraphicsFrameAlloc(0,frameBlock+320,128);
        CommitGameGraphicsFrameAlloc(0,frameBlock+2048+64,512);
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(frameBlock+64);});
        PublishGameGraphicsNativeBytes(frameBlock+64,frameBlock+64+192);
        PublishGameGraphicsNativeBytes(frameBlock+64,frameBlock+64+224); // continued cursor write
        PublishGameGraphicsNativeBytes(frameBlock+2048+64,frameBlock+2048+64+384);
        Reject<std::invalid_argument>([&]{PublishGameGraphicsNativeBytes(frameBlock+64,frameBlock+64+257);});
        Check(FindGameGraphicsStorage(frameBlock+64,256,a) && a.bytes==256,"Frame pool FindGameGraphicsStorage mismatch");
        Check(ResolveGameGraphicsArray(frameBlock+64).bytes==224,"Frame pool ResolveGameGraphicsArray base mismatch");
        Check(ResolveGameGraphicsArray(frameBlock+80).bytes==208,"Frame pool ResolveGameGraphicsArray offset mismatch");
        Check(ResolveGameGraphicsArray(frameBlock+2048+96).bytes==352,"Frame pool half 1 ResolveGameGraphicsArray mismatch");
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(frameBlock+64+224);});
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(frameBlock+320);});
        RegisterGameGraphicsArray(frameBlock+64,128);
        Check(ResolveGameGraphicsArray(frameBlock+64).bytes==128,"Frame pool RegisterGameGraphicsArray bound mismatch");
        ResetGameGraphicsFramePool(0,0);
        Reject<std::invalid_argument>([&]{ResolveGameGraphicsArray(frameBlock+64);});
        Check(!FindGameGraphicsStorage(frameBlock+64,64,a),"Reset frame pool still found old storage");
        Check(ResolveGameGraphicsArray(frameBlock+2048+64).bytes==384,"Resetting half 0 affected half 1");
        CommitGameGraphicsFrameAlloc(0,frameBlock+64,128);
        PublishGameGraphicsNativeBytes(frameBlock+64,frameBlock+64+128);
        Check(ResolveGameGraphicsArray(frameBlock+64).bytes==128,"Re-alloc after reset failed");
        UnregisterGameGraphicsFramePools();
        pool.Free(frameBlock);
        Check(pool.TotalFreeMemory()==free,"Frame pool test leaked allocator memory");
        // Local reservations own their pre-reserved scratch nodes until their
        // actual scope destruction. Selected LeakSanitizer checks that cleanup;
        // the separate unchanged197 primitive gate asserts registry emptiness.
        std::printf("Original allocator graphics metadata: %u checks; exact source ownership/domains; no GX render claim\n",checks);
        return 0;
    }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
