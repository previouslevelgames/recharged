#include "platform/game_allocation_ownership.h"
#include "platform/host_metadata.h"
#include "NL/MemAlloc.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <set>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>
#if defined(__SWITCH__)
#include <cstdio>
#endif

namespace mscharged::platform
{
namespace
{
template<class T> struct HostMetadataAllocator
{
    using value_type = T;
    HostMetadataAllocator() = default;
    template<class U> HostMetadataAllocator(const HostMetadataAllocator<U>&) noexcept {}
    T* allocate(std::size_t count)
    {
        static_assert(alignof(T) <= alignof(std::max_align_t));
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) throw std::bad_alloc();
        return static_cast<T*>(ChargedNativeMetadataAllocate(count * sizeof(T)));
    }
    void deallocate(T* pointer, std::size_t) noexcept { ChargedNativeMetadataRelease(pointer); }
    template<class U> bool operator==(const HostMetadataAllocator<U>&) const noexcept { return true; }
};
struct ByteSpan
{
    std::size_t bytes;
    GameByteDomain domain;
    std::uintptr_t logical_base;
    std::size_t logical_bytes;
    std::uint64_t logical_tag;
    bool graphics_native = false;
};
using ByteSpans = std::map<std::uintptr_t, ByteSpan, std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t, ByteSpan>>>;
struct PendingWrite { std::size_t bytes; std::uint64_t tag; };
using PendingWrites = std::map<std::uintptr_t, PendingWrite, std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t, PendingWrite>>>;
struct GraphicsArrayBound
{
    std::size_t bytes;
    std::uintptr_t logical_base;
    std::size_t logical_bytes;
    std::uint64_t logical_tag;
    GameByteDomain domain;
};
bool SameArrayOrigin(const GraphicsArrayBound& bound, const ByteSpan& origin)
{
    return bound.logical_base == origin.logical_base
        && bound.logical_bytes == origin.logical_bytes
        && bound.logical_tag == origin.logical_tag && bound.domain == origin.domain;
}
using GraphicsArrayBounds = std::map<std::uintptr_t, GraphicsArrayBound, std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t, GraphicsArrayBound>>>;
struct GraphicsStorage
{
    std::size_t bytes;
    std::uint64_t incarnation;
    ByteSpans::node_type native_publication;
    GraphicsArrayBounds array_bounds;
    bool array_aliases = false;
    // Left above an original pool rewind; still backed until reallocated.
    bool rewound = false;
};
using GraphicsStorageSpans = std::map<std::uintptr_t, GraphicsStorage, std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t, GraphicsStorage>>>;
struct NativeBacking;
// Committed backings by native storage address. Each backing's storage is its
// own live host allocation, so live native ranges never overlap and at most
// one backing contains a native address. Lookups use this instead of scanning
// every allocation record; the registry mutex protects it.
struct NativeIndexEntry {
    std::uintptr_t source;
    const NativeBacking* backing;
};
using NativeBackingIndex=std::map<std::uintptr_t,NativeIndexEntry,std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t,NativeIndexEntry>>>;
struct NativeBacking {
    void* data;
    std::size_t bytes, source_bytes;
    std::uint64_t logical_tag;
    // Set once committed; every retirement path destroys the backing, which
    // removes its index entry under the registry mutex.
    NativeBackingIndex* index = nullptr;
    NativeBacking(std::size_t nativeBytes, std::size_t sourceBytes, std::uint64_t tag)
        : data(ChargedNativeMetadataAllocate(nativeBytes)), bytes(nativeBytes), source_bytes(sourceBytes), logical_tag(tag) {}
    NativeBacking(const NativeBacking&)=delete;
    NativeBacking& operator=(const NativeBacking&)=delete;
    NativeBacking(NativeBacking&& other) noexcept
        : data(std::exchange(other.data,nullptr)), bytes(other.bytes), source_bytes(other.source_bytes), logical_tag(other.logical_tag),
          index(std::exchange(other.index,nullptr)) {}
    ~NativeBacking() {
        if (index) index->erase(reinterpret_cast<std::uintptr_t>(data));
        ChargedNativeMetadataRelease(data);
    }
};
using NativeBackings=std::map<std::uintptr_t,NativeBacking,std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t,NativeBacking>>>;
struct DeviceLease
{
    void* data = nullptr;
    void (*release)(void*) = nullptr;
    DeviceLease() = default;
    DeviceLease(std::size_t bytes, void (*callback)(void*))
        : data(ChargedNativeMetadataAllocate(bytes)), release(callback)
    {
        std::memset(data, 0, bytes);
    }
    DeviceLease(const DeviceLease&) = delete;
    DeviceLease& operator=(const DeviceLease&) = delete;
    DeviceLease(DeviceLease&& other) noexcept
        : data(std::exchange(other.data, nullptr)), release(other.release) {}
    DeviceLease& operator=(DeviceLease&& other) noexcept
    {
        if (data) std::terminate(); // Commit only replaces an empty device slot.
        data = std::exchange(other.data, nullptr); release = other.release;
        return *this;
    }
    void Reset()
    {
        if (!data) return;
        release(data); // Actual device transfer/pin ownership drains here.
        ChargedNativeMetadataRelease(data);
        data = nullptr;
    }
    ~DeviceLease() { Reset(); }
};
struct MemoryStorage { std::size_t bytes; const void* owner; std::uint64_t incarnation; };
using MemoryStorageSpans=std::map<std::uintptr_t,MemoryStorage,std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t,MemoryStorage>>>;
struct HeapMetadata {
    void* data;
    std::size_t bytes;
    std::uintptr_t source;
    std::size_t source_bytes;
    HeapMetadata(std::uintptr_t base,std::size_t logical,std::size_t physical)
        : data(ChargedNativeMetadataAllocate(physical)),bytes(physical),source(base),source_bytes(logical) {}
    HeapMetadata(const HeapMetadata&)=delete;
    HeapMetadata& operator=(const HeapMetadata&)=delete;
    HeapMetadata(HeapMetadata&& other) noexcept
        : data(std::exchange(other.data,nullptr)),bytes(other.bytes),source(other.source),source_bytes(other.source_bytes) {}
    ~HeapMetadata() { ChargedNativeMetadataRelease(data); }
};
using HeapMetadataRecords=std::map<std::uintptr_t,HeapMetadata,std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t,HeapMetadata>>>;
struct Allocation
{
    MemoryAllocator* owner;
    std::uintptr_t arena;
    unsigned int arena_bytes;
    unsigned long bytes;
    std::uint64_t incarnation;
    ByteSpans byte_spans;
    PendingWrites pending_writes;
    std::uint64_t next_write = 1;
    GraphicsStorageSpans graphics_storage;
    NativeBackings native_backings;
    MemoryStorageSpans memory_storage;
    HeapMetadataRecords heap_metadata;
    DeviceLease device;
    std::uint64_t saved_epoch = 0; // the checkpoint epoch its facts were last copied in
#if defined(__SWITCH__)
    unsigned long bytes_check = ~bytes; // tells a damaged record from a real overrun in the log
#endif
};
using Records = std::map<std::uintptr_t, Allocation, std::less<std::uintptr_t>,
    HostMetadataAllocator<std::pair<const std::uintptr_t, Allocation>>>;
// The facts of an allocation a rollback restores: what its bytes hold, its
// unfinished producers, graphics suballocations and MEM children.
struct Facets
{
    ByteSpans byte_spans;
    PendingWrites pending_writes;
    GraphicsStorageSpans graphics_storage;
    MemoryStorageSpans memory_storage;
};
ByteSpans::node_type CloneNode(const ByteSpans::node_type& node)
{
    if (node.empty()) return {};
    ByteSpans temporary;
    temporary.emplace(node.key(), node.mapped());
    return temporary.extract(node.key());
}
// GraphicsStorage holds a node handle, which a map copy cannot copy.
GraphicsStorageSpans CloneGraphics(const GraphicsStorageSpans& spans)
{
    GraphicsStorageSpans copy;
    for (const auto& [base, storage] : spans)
        copy.emplace(base, GraphicsStorage{storage.bytes, storage.incarnation, CloneNode(storage.native_publication),
                                           storage.array_bounds, storage.array_aliases, storage.rewound});
    return copy;
}
using HeapOwners = std::set<std::uintptr_t, std::less<std::uintptr_t>, HostMetadataAllocator<std::uintptr_t>>;
// Rollback checkpoint: an allocation (empty node), a free (the record it
// removed) or an allocation's facts before their first change after a mark,
// undone in reverse order after the arenas were restored. A lossy free erased
// a record that cannot be undone.
struct CheckpointEntry
{
    std::uintptr_t key;
    Records::node_type removed;
    bool lossy = false;
    std::optional<Facets> facets;
};
using CheckpointJournal = std::vector<CheckpointEntry, HostMetadataAllocator<CheckpointEntry>>;
struct Registry
{
    std::mutex mutex;
    // Declared before records: committed backings remove themselves from it
    // when records are destroyed.
    NativeBackingIndex native_index;
    Records records;
    // Records that own native MEM headers. A header always lies inside its
    // owning record, so a freed range only needs checking against these.
    HeapOwners heap_owners;
    std::uint64_t next_incarnation = 1;
    std::uint64_t next_graphics_incarnation = 1;
    std::uint64_t next_memory_incarnation = 1;
    bool checkpoint = false;
    CheckpointJournal journal;
    std::size_t journal_base = 0;  // entries trimmed from its front
    std::uint64_t epoch = 0;       // advanced by Begin, every mark and every rollback
    bool (*keep)(std::uintptr_t address) = nullptr; // memory the rollback leaves alone
    std::uint64_t copies = 0, untracked = 0, failed_copies = 0;
    std::uint64_t checkpoint_incarnation = 0;
    std::uint64_t byte_writes_started = 0;
    // Byte write reservations alive: producers (disc reads) under way, counted
    // so that asking needs no walk through every record. Those into memory
    // the rollback leaves alone (IgnoreGameByteProducersIn) are not counted.
    std::uint64_t live_reservations = 0;
    std::uintptr_t ignored_start = 0, ignored_end = 0;
};
Registry& State()
{
    // Constructed on first use; no dependence on another TU's static order.
    // The explicit C allocation boundary keeps nodes in the host CRT even when
    // this registry is compiled inside the original-game module.
    static Registry registry;
    return registry;
}
std::atomic<GameAllocationObserver> sAllocationObserver{nullptr};
void NotifyAllocationObserver(bool allocate, const void* pointer, unsigned long bytes,
                              const MemoryAllocator* owner)
{
    if (auto observer = sAllocationObserver.load(std::memory_order_acquire))
        observer(allocate, pointer, bytes, owner);
}
struct Pending
{
    Records::node_type record;
    Pending(MemoryAllocator& owner, unsigned long bytes, std::uint64_t incarnation)
    {
        Records temporary;
        temporary.emplace(0, Allocation{&owner,
            reinterpret_cast<std::uintptr_t>(owner.m_memory), owner.m_memory_size, bytes, incarnation});
        record = temporary.extract(0);
    }
};
struct PendingDevice
{
    DeviceLease lease;
    std::uint64_t minimum_incarnation;
    std::uintptr_t address = 0;
    std::uint64_t incarnation = 0;
    PendingDevice(std::size_t bytes, void (*release)(void*), std::uint64_t minimum)
        : lease(bytes, release), minimum_incarnation(minimum) {}
};
void RetireDeviceRange(Records& records, std::uintptr_t address, unsigned long bytes)
{
    auto first = records.lower_bound(address);
    auto last = records.lower_bound(address + bytes);
    for (auto it = first; it != last; ++it) it->second.device.Reset();
}
bool Overlaps(std::uintptr_t a, std::size_t n, std::uintptr_t b, std::size_t m);
void ValidateNoLiveHeapMetadata(const Registry& state,std::uintptr_t address,std::size_t bytes)
{
    for(const auto base:state.heap_owners) {
        const auto owner=state.records.find(base);
        if(owner==state.records.end())continue;
        for(const auto& [key,heap]:owner->second.heap_metadata)
            if(Overlaps(heap.source,heap.source_bytes,address,bytes))
                throw std::logic_error("Original allocation still owns live native MEM headers");
    }
}
void EraseBackingRange(Registry& state, std::uintptr_t address, unsigned long bytes)
{
    // Child heaps can be contained in an allocation from another original heap.
    // Retiring that backing invalidates their metadata without running new game
    // destructors or altering the original bulk-discard operation.
    auto& records = state.records;
    ValidateNoLiveHeapMetadata(state,address,bytes);
    RetireDeviceRange(records, address, bytes);
    auto first = records.lower_bound(address);
    auto last = records.lower_bound(address + bytes);
    records.erase(first, last);
    state.heap_owners.erase(state.heap_owners.lower_bound(address), state.heap_owners.lower_bound(address + bytes));
}
bool Contains(std::uintptr_t base, std::size_t bytes, std::uintptr_t address, std::size_t count)
{
    return count && address >= base && address - base < bytes
        && count <= bytes - (address - base);
}
bool Overlaps(std::uintptr_t a, std::size_t n, std::uintptr_t b, std::size_t m)
{
    return n && m && (a <= b ? b - a < n : a - b < m);
}
#if defined(__SWITCH__)
// No debugger and no core dump there: the message carries the numbers.
[[noreturn]] void ThrowSpanLeaves(const Records::value_type& record, std::uintptr_t address, std::size_t count)
{
    const auto& [base, allocation] = record;
    char text[256];
    std::snprintf(text, sizeof text, "Byte span leaves its actual source allocation (0x%lx + %lu, "
        "allocation 0x%lx + %lu number %lu%s, arena 0x%lx + %u)",
        static_cast<unsigned long>(address), static_cast<unsigned long>(count), static_cast<unsigned long>(base),
        allocation.bytes, static_cast<unsigned long>(allocation.incarnation),
        allocation.bytes_check == ~allocation.bytes ? "" : ", its record was overwritten",
        static_cast<unsigned long>(allocation.arena), allocation.arena_bytes);
    throw std::invalid_argument(text);
}
#endif
Records::iterator Containing(Records& records, std::uintptr_t address, std::size_t count)
{
    if (!count) return records.end();
    auto candidate = records.upper_bound(address);
    while (candidate != records.begin())
    {
        --candidate;
        // Select by the starting byte first. An extent leaving this actual
        // child must fail; it must never fall back to an outer allocation.
        if (!Contains(candidate->first, candidate->second.bytes, address, 1)) continue;
        if (!Contains(candidate->first, candidate->second.bytes, address, count))
#if defined(__SWITCH__)
            ThrowSpanLeaves(*candidate, address, count);
#else
            throw std::invalid_argument("Byte span leaves its actual source allocation");
#endif
        auto child = records.upper_bound(address);
        if (child != records.end() && child->first - address < count)
            throw std::invalid_argument("Byte span crosses a live nested allocation");
        return candidate;
    }
    return records.end();
}
GameAllocationSpan Describe(Records::iterator found)
{
    return {reinterpret_cast<void*>(found->first), found->second.bytes,
            found->second.owner, found->second.incarnation};
}
// Before an allocation's facts change: the first change after a mark copies
// them into the journal, which a rollback puts back. Memory a rollback leaves
// alone keeps its facts as they are.
void Preserve(Registry& state, std::uintptr_t key, Allocation& allocation)
{
    if (!state.checkpoint || allocation.saved_epoch == state.epoch || (state.keep && state.keep(key))) return;
    CheckpointEntry entry{key, {}};
    entry.facets.emplace(Facets{allocation.byte_spans, allocation.pending_writes,
                                CloneGraphics(allocation.graphics_storage), allocation.memory_storage});
    state.journal.push_back(std::move(entry));
    allocation.saved_epoch = state.epoch;
    ++state.copies;
}
void Preserve(Registry& state, Records::iterator record) { Preserve(state, record->first, record->second); }
// Where nothing may throw: a failed copy is counted, the rollback past it is wrong.
void PreserveNoThrow(Registry& state, Records::iterator record) noexcept
{
    try { Preserve(state, record); }
    catch (...) { ++state.failed_copies; }
}
// A change the journal does not follow (native data, MEM headers, device leases).
void Untracked(Registry& state, std::uintptr_t key)
{
    if (state.checkpoint && !(state.keep && state.keep(key))) ++state.untracked;
}
struct HeapFound { Records::iterator allocation; HeapMetadataRecords::iterator heap; };
HeapFound HeapOwner(Registry& state,const void* owner) {
    const auto address=reinterpret_cast<std::uintptr_t>(owner);
    // The existing owner set is published before any native MEM header and
    // retired with its last header or source allocation. Its address order is
    // exactly the order of the containing allocation map; empty records do
    // not contribute a candidate or alter first-match/error semantics.
    for(const auto base:state.heap_owners) {
        auto a=state.records.find(base);
        if(a==state.records.end())continue;
        auto h=a->second.heap_metadata.find(address);
        if(h!=a->second.heap_metadata.end())return {a,h};
    }
    return {state.records.end(),{}};
}
GameHeapMetadataSpan DescribeHeap(HeapFound found) {
    const auto& h=found.heap->second;
    return {h.data,h.bytes,reinterpret_cast<const void*>(h.source),h.source_bytes,Describe(found.allocation)};
}
void ValidateHeapChildren(Registry& state,HeapFound found,const void* pointer,std::size_t bytes) {
    const auto address=reinterpret_cast<std::uintptr_t>(pointer);
    for(const auto base:state.heap_owners) {
        const auto a=state.records.find(base);
        if(a==state.records.end())continue;
        for(const auto& [key,h]:a->second.heap_metadata)
            if(key!=found.heap->first && Overlaps(address,bytes,h.source,h.source_bytes)
                && Contains(found.heap->second.source,found.heap->second.source_bytes,h.source,h.source_bytes))
                throw std::logic_error("Source MEM retirement still contains a live child heap");
    }
}
void ValidateHeapStorageRetirement(HeapFound found) {
    // Exactly the same crossing checks required by RetireMemory, before the
    // original heap/list or bytes can change. No callback is invoked here.
    auto& parent=found.allocation->second;
    for(const auto& [address,child]:parent.memory_storage) {
        if(child.owner!=reinterpret_cast<const void*>(found.heap->first))continue;
        for(const auto& [base,span]:parent.byte_spans)
            if(Overlaps(base,span.bytes,address,child.bytes) && !Contains(address,child.bytes,base,span.bytes))
                throw std::logic_error("MEM retirement found a crossing completed domain");
        for(const auto& [base,span]:parent.graphics_storage)
            if(Overlaps(base,span.bytes,address,child.bytes) && !Contains(address,child.bytes,base,span.bytes))
                throw std::logic_error("MEM retirement cuts live graphics storage");
    }
}
MemoryStorageSpans::iterator ContainingMemory(Allocation& allocation, std::uintptr_t address, std::size_t count) {
    auto& spans=allocation.memory_storage;
    auto candidate=spans.upper_bound(address);
    if(candidate==spans.begin())return spans.end();
    --candidate;
    if(candidate->first==address && !candidate->second.bytes)
        throw std::invalid_argument("Source zero-size MEM request grants no readable bytes");
    if(!Contains(candidate->first,candidate->second.bytes,address,1))return spans.end();
    if(!Contains(candidate->first,candidate->second.bytes,address,count))
        throw std::invalid_argument("Byte span leaves its actual MEM child storage");
    return candidate;
}
void ValidateMemoryExtent(Allocation& allocation,std::uintptr_t address,std::size_t count) {
    if(!count)return;
    if(ContainingMemory(allocation,address,count)!=allocation.memory_storage.end())return;
    auto next=allocation.memory_storage.lower_bound(address);
    if(next!=allocation.memory_storage.end() && next->first-address<count)
        throw std::invalid_argument("Byte span crosses live MEM child storage; parent capacity cannot grant it");
}
GraphicsStorageSpans::iterator ContainingGraphics(Allocation& allocation,
                                                  std::uintptr_t address, std::size_t count)
{
    auto& spans = allocation.graphics_storage;
    auto candidate = spans.upper_bound(address);
    if (candidate == spans.begin()) return spans.end();
    --candidate;
    if (!Contains(candidate->first, candidate->second.bytes, address, 1)) return spans.end();
    if (!Contains(candidate->first, candidate->second.bytes, address, count))
        throw std::invalid_argument("Byte span leaves its actual graphics suballocation");
    return candidate;
}
void ValidateGraphicsExtent(Allocation& allocation, std::uintptr_t address, std::size_t count)
{
    auto& spans = allocation.graphics_storage;
    auto found = ContainingGraphics(allocation, address, count);
    if (found != spans.end()) return;
    auto next = spans.lower_bound(address);
    if (next != spans.end() && next->first - address < count)
        throw std::invalid_argument("Byte span crosses a live graphics suballocation");
}
GameGraphicsStorageSpan DescribeGraphics(Records::iterator owner, GraphicsStorageSpans::iterator storage)
{
    return {reinterpret_cast<const void*>(storage->first), storage->second.bytes,
            Describe(owner), storage->second.incarnation};
}
bool Completed(Allocation& allocation, std::uintptr_t address, std::size_t count, ByteSpan& origin)
{
    if (!count) return false;
    auto span = allocation.byte_spans.upper_bound(address);
    if (span == allocation.byte_spans.begin()) return false;
    --span;
    if (!Contains(span->first, span->second.bytes, address, 1)) return false;
    origin = span->second;
    if (!Contains(origin.logical_base, origin.logical_bytes, address, count)) return false;
    auto cursor = address;
    while (count)
    {
        if (span == allocation.byte_spans.end()
            || !Contains(span->first, span->second.bytes, cursor, 1)
            || span->second.logical_tag != origin.logical_tag
            || span->second.logical_base != origin.logical_base
            || span->second.logical_bytes != origin.logical_bytes) return false;
        const auto available = span->second.bytes - (cursor - span->first);
        const auto take = count < available ? count : available;
        cursor += take; count -= take; ++span;
    }
    return true;
}
struct PendingBytes
{
    std::uintptr_t allocation;
    std::uint64_t incarnation;
    std::uint64_t tag;
    ByteSpans::node_type completed;
    PendingWrites::node_type active;
    ByteSpan prior_origin{};
    bool has_prior_origin;
    bool preserve_origin = false;
    std::uintptr_t graphics_base = 0;
    std::uint64_t graphics_incarnation = 0;
    std::uintptr_t memory_base = 0;
    std::uint64_t memory_incarnation = 0;
    bool counted = false; // among the producers CurrentGameByteProducers reports
    PendingBytes(Records::iterator owner, std::uintptr_t address,
                 std::size_t logical, std::size_t physical, std::uint64_t write)
        : allocation(owner->first), incarnation(owner->second.incarnation), tag(write),
          has_prior_origin(Completed(owner->second, address, logical, prior_origin))
    {
        auto memory=ContainingMemory(owner->second,address,physical);
        if(memory!=owner->second.memory_storage.end()) {
            memory_base=memory->first;memory_incarnation=memory->second.incarnation;
        }
        auto graphics = ContainingGraphics(owner->second, address, physical);
        if (graphics != owner->second.graphics_storage.end())
        {
            graphics_base = graphics->first;
            graphics_incarnation = graphics->second.incarnation;
        }
        ByteSpans temporary;
        temporary.emplace(address, ByteSpan{logical, GameByteDomain::WiiSerialized, address, logical, write});
        completed = temporary.extract(address);
        PendingWrites writes;
        writes.emplace(address, PendingWrite{physical, write});
        active = writes.extract(address);
    }
};
ByteSpans::node_type ReservedByteNode()
{
    ByteSpans temporary;
    temporary.emplace(0, ByteSpan{});
    return temporary.extract(0);
}
// A contiguous retired range can split at most one preexisting disjoint span
// into two pieces. Reuse a pre-reserved node for that case; all other trims are
// in-place/extract operations and preserve unaffected source logical origins.
void RetireCompletedByteRange(Allocation& owner, std::uintptr_t address, std::size_t bytes,
                              ByteSpans::node_type& split)
{
    const auto end = address + bytes;
    // Completed spans are disjoint. Only the predecessor and spans starting
    // before the retired end can overlap; retain unrelated nodes in place.
    auto i = owner.byte_spans.upper_bound(address);
    if (i != owner.byte_spans.begin()) --i;
    while (i != owner.byte_spans.end() && i->first < end)
    {
        auto current = i++;
        const auto base = current->first;
        auto& span = current->second;
        if (!Overlaps(base, span.bytes, address, bytes)) continue;
        const bool left = base < address;
        const bool right = end - base < span.bytes;
        if (left && right)
        {
            if (split.empty()) throw std::logic_error("Byte retirement split reservation was consumed");
            auto suffix = span;
            suffix.bytes = span.bytes - (end - base);
            span.bytes = address - base;
            split.key() = end;
            split.mapped() = suffix;
            auto inserted = owner.byte_spans.insert(std::move(split));
            if (!inserted.inserted) throw std::logic_error("Byte retirement suffix address conflict");
        }
        else if (left) span.bytes = address - base;
        else if (right)
        {
            auto node = owner.byte_spans.extract(current);
            node.mapped().bytes -= end - base;
            node.key() = end;
            auto inserted = owner.byte_spans.insert(std::move(node));
            if (!inserted.inserted) throw std::logic_error("Byte retirement trim address conflict");
        }
        else owner.byte_spans.erase(current);
    }
}
void RetireByteRange(Allocation& owner, std::uintptr_t address, std::size_t bytes,
                     ByteSpans::node_type& split)
{
    RetireCompletedByteRange(owner, address, bytes, split);
    for (auto i = owner.pending_writes.begin(); i != owner.pending_writes.end();)
    {
        if (Overlaps(i->first, i->second.bytes, address, bytes)) i = owner.pending_writes.erase(i);
        else ++i;
    }
}
struct PendingNativeBacking {
    std::uintptr_t allocation;
    std::uint64_t incarnation;
    NativeBackings::node_type record;
    PendingNativeBacking(Records::iterator owner, std::uintptr_t source, std::size_t sourceBytes,
                         std::size_t nativeBytes, std::uint64_t tag)
        : allocation(owner->first), incarnation(owner->second.incarnation) {
        NativeBackings temporary;
        temporary.emplace(source,NativeBacking(nativeBytes,sourceBytes,tag));
        record=temporary.extract(source);
    }
};
void RetireNativeBackings(Allocation& owner,std::uintptr_t address,std::size_t bytes) {
    // Attachments can overlap/nest. Every earlier covering range remains a
    // candidate; later nonoverlapping starts are skipped without rebuilding
    // existing byte-span nodes or changing their optimized retirement.
    const auto end=address+bytes;
    for(auto i=owner.native_backings.begin();i!=owner.native_backings.end() && i->first<end;) {
        if(Overlaps(i->first,i->second.source_bytes,address,bytes))i=owner.native_backings.erase(i);
        else ++i;
    }
}
struct PendingHeapMetadata {
    std::uintptr_t allocation;
    std::uint64_t incarnation;
    HeapMetadataRecords::node_type record;
    PendingHeapMetadata(Records::iterator parent,std::uintptr_t base,std::size_t logical,std::size_t physical)
        : allocation(parent->first),incarnation(parent->second.incarnation) {
        HeapMetadataRecords temporary;
        temporary.emplace(0,HeapMetadata(base,logical,physical));
        record=temporary.extract(0);
    }
};
struct PendingMemoryStorage {
    std::uintptr_t allocation;
    std::uint64_t incarnation;
    MemoryStorageSpans::node_type record;
    ByteSpans::node_type split;
    PendingMemoryStorage(Records::iterator parent,const void* sourceOwner,std::size_t bytes,std::uint64_t generation)
        : allocation(parent->first),incarnation(parent->second.incarnation),split(ReservedByteNode()) {
        MemoryStorageSpans temporary;
        temporary.emplace(0,MemoryStorage{bytes,sourceOwner,generation});
        record=temporary.extract(0);
    }
};
void RetireMemory(Allocation& parent,MemoryStorageSpans::iterator child) {
    const auto address=child->first,bytes=child->second.bytes;
    // Registration clears crossing parent domains; every subsequent producer
    // is bounded by this exact child. Retirement therefore needs no split/OOM.
    for(const auto& [base,span]:parent.byte_spans)
        if(Overlaps(base,span.bytes,address,bytes) && !Contains(address,bytes,base,span.bytes))
            throw std::logic_error("MEM retirement found a crossing completed domain");
    for(const auto& [base,span]:parent.graphics_storage)
        if(Overlaps(base,span.bytes,address,bytes) && !Contains(address,bytes,base,span.bytes))
            throw std::logic_error("MEM retirement cuts live graphics storage");
    ByteSpans::node_type noSplit;
    RetireByteRange(parent,address,bytes,noSplit);
    RetireNativeBackings(parent,address,bytes);
    auto first=parent.graphics_storage.lower_bound(address);
    auto last=parent.graphics_storage.lower_bound(address+bytes);
    parent.graphics_storage.erase(first,last);
    parent.memory_storage.erase(child);
}
struct PendingGraphicsStorage
{
    GraphicsStorageSpans::node_type record;
    ByteSpans::node_type split;
    PendingGraphicsStorage(std::size_t bytes, std::uint64_t incarnation) : split(ReservedByteNode())
    {
        GraphicsStorageSpans temporary;
        temporary.emplace(0, GraphicsStorage{bytes, incarnation, ReservedByteNode()});
        record = temporary.extract(0);
    }
};
struct PendingGraphicsRetirement
{
    ByteSpans::node_type split = ReservedByteNode();
};
std::uint32_t HeaderWord(const unsigned char* bytes, GameByteDomain domain)
{
    if (domain == GameByteDomain::WiiSerialized)
        return (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16)
            | (std::uint32_t(bytes[2]) << 8) | std::uint32_t(bytes[3]);
    if (domain != GameByteDomain::NativeHeader)
        throw std::invalid_argument("Native payload is not a chunk-header domain");
    std::uint32_t result; std::memcpy(&result, bytes, sizeof(result)); return result;
}
}

GameAllocationReservation::GameAllocationReservation(MemoryAllocator& owner, unsigned long bytes)
    : pending_(nullptr)
{
    auto& state = State();
    std::uint64_t incarnation;
    {
        std::lock_guard lock(state.mutex);
        if (!state.next_incarnation) throw std::overflow_error("Allocation incarnation exhausted");
        incarnation = state.next_incarnation++;
    }
    void* storage = ChargedNativeMetadataAllocate(sizeof(Pending));
    try { pending_ = new (storage) Pending(owner, bytes, incarnation); }
    catch (...) { ChargedNativeMetadataRelease(storage); throw; }
}
GameAllocationReservation::~GameAllocationReservation()
{
    if (pending_)
    {
        static_cast<Pending*>(pending_)->~Pending();
        ChargedNativeMetadataRelease(pending_);
    }
}
void GameAllocationReservation::Commit(void* pointer)
{
    auto& pending = *static_cast<Pending*>(pending_);
    pending.record.key() = reinterpret_cast<std::uintptr_t>(pointer);
    const MemoryAllocator* owner = pending.record.mapped().owner;
    const unsigned long bytes = pending.record.mapped().bytes;
    auto& state = State();
    {
        std::lock_guard lock(state.mutex);
        auto insertion = state.records.insert(std::move(pending.record));
        if (!insertion.inserted)
        {
            pending.record = std::move(insertion.node);
            throw std::logic_error("Original allocator returned an already live allocation");
        }
        // New in this epoch: a rollback to the last mark erases it whole.
        insertion.position->second.saved_epoch = state.epoch;
        if (state.checkpoint) state.journal.push_back({reinterpret_cast<std::uintptr_t>(pointer), {}});
    }
    NotifyAllocationObserver(true, pointer, bytes, owner);
}
GameAllocationDeviceReservation::GameAllocationDeviceReservation(
    std::size_t metadataBytes, void (*release)(void*)) : pending_(nullptr)
{
    if (!metadataBytes || !release)
        throw std::invalid_argument("Game device lease has no metadata/release contract");
    void* storage = ChargedNativeMetadataAllocate(sizeof(PendingDevice));
    try
    {
        auto& state = State(); std::lock_guard lock(state.mutex);
        pending_ = new(storage) PendingDevice(metadataBytes, release, state.next_incarnation);
    }
    catch (...) { ChargedNativeMetadataRelease(storage); throw; }
}
GameAllocationDeviceReservation::~GameAllocationDeviceReservation()
{
    static_cast<PendingDevice*>(pending_)->~PendingDevice();
    ChargedNativeMetadataRelease(pending_);
}
void* GameAllocationDeviceReservation::Data() const noexcept
{
    return static_cast<PendingDevice*>(pending_)->lease.data;
}
void GameAllocationDeviceReservation::Prepare(const void* pointer, std::size_t bytes)
{
    auto& pending = *static_cast<PendingDevice*>(pending_);
    if (!pending.lease.data || pending.incarnation || !pointer || !bytes)
        throw std::invalid_argument("Game device lease preparation is not a fresh positive request");
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    auto found = state.records.find(address);
    if (found == state.records.end() || found->second.incarnation < pending.minimum_incarnation
        || bytes > found->second.bytes || found->second.device.data
        || Containing(state.records, address, bytes) != found)
        throw std::invalid_argument("Game device lease requires its exact fresh original allocation");
    pending.address = address; pending.incarnation = found->second.incarnation;
}
void GameAllocationDeviceReservation::Commit()
{
    auto& pending = *static_cast<PendingDevice*>(pending_);
    if (!pending.lease.data || !pending.incarnation)
        throw std::invalid_argument("Game device lease has no prepared live source owner");
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto found = state.records.find(pending.address);
    if (found == state.records.end() || found->second.incarnation != pending.incarnation
        || found->second.device.data)
        throw std::invalid_argument("Game device source allocation was retired/reused");
    Untracked(state, found->first);
    found->second.device = std::move(pending.lease);
}
void RetireGameAllocationDevicePins(const void* pointer)
{
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    auto found = state.records.find(address);
    if (found == state.records.end())
        throw std::invalid_argument("Device pin retirement has no exact original allocation");
    // Every original free comes here; count only a lease actually retired.
    for (auto it = found; it != state.records.end() && it->first < address + found->second.bytes; ++it)
        if (it->second.device.data) Untracked(state, it->first);
    RetireDeviceRange(state.records, address, found->second.bytes);
}
bool FindGameAllocationSpan(const void* pointer, std::size_t bytes, GameAllocationSpan& result)
{
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto found = Containing(state.records, reinterpret_cast<std::uintptr_t>(pointer), bytes);
    if (found == state.records.end()) return false;
    ValidateMemoryExtent(found->second,reinterpret_cast<std::uintptr_t>(pointer),bytes);
    result = Describe(found); return true;
}
bool FindGameCompletedSpan(const void* pointer, std::size_t bytes, GameCompletedSpan& result)
{
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto address = reinterpret_cast<std::uintptr_t>(pointer);
    auto found = Containing(state.records, address, bytes);
    if (found == state.records.end()) return false;
    ValidateMemoryExtent(found->second,address,bytes);
    ByteSpan origin{};
    if (!Completed(found->second, address, bytes, origin)) return false;
    result = {reinterpret_cast<const void*>(origin.logical_base), origin.logical_bytes, Describe(found)};
    return true;
}
GameByteDomain FindGameByteDomain(const void* pointer, std::size_t bytes)
{
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    auto found = Containing(state.records, address, bytes);
    if (found == state.records.end()) throw std::invalid_argument("Bytes have no actual source allocation");
    ValidateMemoryExtent(found->second,address,bytes);
    auto span = found->second.byte_spans.upper_bound(address);
    if (span != found->second.byte_spans.begin())
    {
        --span;
        if (Contains(span->first, span->second.bytes, address, bytes)) return span->second.domain;
    }
    throw std::invalid_argument("Bytes have no uniform completed explicit domain");
}
void ProjectGameNativeHeaders(const void* source, std::size_t sourceBytes,
                              const GameCompletedSpan& expected,
                              const GameNativeHeaderProjection* projections,
                              std::size_t count)
{
    if (!sourceBytes || !count || !projections)
        throw std::invalid_argument("Native header projection requires source and structural records");
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto address = reinterpret_cast<std::uintptr_t>(source);
    if (sourceBytes > std::numeric_limits<std::uintptr_t>::max() - address)
        throw std::out_of_range("Native header source address extent overflows");
    auto owner = Containing(state.records, address, sourceBytes);
    ByteSpan origin{};
    if (owner == state.records.end() || !Completed(owner->second, address, sourceBytes, origin)
        || owner->first != reinterpret_cast<std::uintptr_t>(expected.allocation.base)
        || owner->second.owner != expected.allocation.owner
        || owner->second.bytes != expected.allocation.bytes
        || owner->second.incarnation != expected.allocation.incarnation
        || origin.logical_base != reinterpret_cast<std::uintptr_t>(expected.base)
        || origin.logical_bytes != expected.bytes)
        throw std::invalid_argument("Native header projection lost its retained completed source");
    ValidateMemoryExtent(owner->second, address, sourceBytes);
    ValidateGraphicsExtent(owner->second, address, sourceBytes);
    // Completed() proved contiguous coverage with one original logical origin.
    // Reject mixed or already-converted input, without changing that coverage.
    auto span = owner->second.byte_spans.upper_bound(address); --span;
    auto cursor = address; auto remaining = sourceBytes;
    while (remaining)
    {
        if (span->second.domain != GameByteDomain::WiiSerialized)
            throw std::invalid_argument("Native header projection requires original Wii serialized bytes");
        const auto available = span->second.bytes - (cursor - span->first);
        const auto take = remaining < available ? remaining : available;
        cursor += take; remaining -= take; ++span;
    }
    for (const auto& [base, active] : owner->second.pending_writes)
        if (Overlaps(base, active.bytes, address, sourceBytes))
            throw std::logic_error("Native header projection overlaps an active source producer");
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& record = projections[i];
        const auto destination = reinterpret_cast<std::uintptr_t>(record.destination);
        const auto native = reinterpret_cast<std::uintptr_t>(record.native);
        if (!record.native || !Contains(address, sourceBytes, destination, record.bytes)
            || record.bytes > std::numeric_limits<std::uintptr_t>::max() - native
            || Overlaps(address, sourceBytes, native, record.bytes))
            throw std::invalid_argument("Native header projection leaves its source or aliases raw input");
        for (std::size_t j = 0; j < i; ++j)
            if (Overlaps(destination, record.bytes,
                         reinterpret_cast<std::uintptr_t>(projections[j].destination), projections[j].bytes))
                throw std::invalid_argument("Native header projection has overlapping structural records");
    }
    struct Publication
    {
        ByteSpans::node_type completed;
        ByteSpans::node_type split;
    };
    std::vector<Publication, HostMetadataAllocator<Publication>> reserved;
    reserved.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        Publication publication{ReservedByteNode(), ReservedByteNode()};
        publication.completed.key() = reinterpret_cast<std::uintptr_t>(projections[i].destination);
        publication.completed.mapped() = origin;
        publication.completed.mapped().bytes = projections[i].bytes;
        publication.completed.mapped().domain = GameByteDomain::NativeHeader;
        publication.completed.mapped().graphics_native = false;
        reserved.push_back(std::move(publication));
    }
    Preserve(state, owner);
    // No allocation follows this point. The one registry lock protects domain
    // publication; quiescent caller ownership protects actual payload reads.
    // Retiring native metadata invokes only the host metadata release boundary,
    // never a device lease callback or a source callback.
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& record = projections[i];
        const auto destination = reinterpret_cast<std::uintptr_t>(record.destination);
        RetireCompletedByteRange(owner->second, destination, record.bytes, reserved[i].split);
        RetireNativeBackings(owner->second, destination, record.bytes);
        std::memcpy(record.destination, record.native, record.bytes);
        auto inserted = owner->second.byte_spans.insert(std::move(reserved[i].completed));
        if (!inserted.inserted) std::terminate(); // Disjoint validated ranges cannot collide.
    }
}
GameByteWriteReservation::GameByteWriteReservation(void* destination, std::size_t logicalBytes,
                                                 std::size_t physicalBytes) : pending_(nullptr)
{
    if (!logicalBytes) throw std::invalid_argument("A byte reservation requires positive logical bytes");
    if (!physicalBytes) physicalBytes = logicalBytes;
    if (physicalBytes < logicalBytes) throw std::invalid_argument("Physical write is shorter than logical bytes");
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto address = reinterpret_cast<std::uintptr_t>(destination);
    auto owner = Containing(state.records, address, physicalBytes);
    if (owner == state.records.end()) throw std::invalid_argument("Byte write has no actual source allocation");
    ValidateMemoryExtent(owner->second,address,physicalBytes);
    ValidateGraphicsExtent(owner->second, address, physicalBytes);
    // Pending producers are positive, disjoint physical ranges: the sole
    // insertion below rejects overlaps before publication, and retirement only
    // erases them. Any overlap is therefore in the predecessor or first range
    // beginning at/after this address. Keep the original overflow-safe predicate.
    const auto& writes = owner->second.pending_writes;
    const auto next = writes.lower_bound(address);
    if (next != writes.begin())
    {
        auto prior = next; --prior;
        if (Overlaps(prior->first, prior->second.bytes, address, physicalBytes))
            throw std::logic_error("Concurrent overlapping byte producers are unsupported");
    }
    if (next != writes.end() && Overlaps(next->first, next->second.bytes, address, physicalBytes))
        throw std::logic_error("Concurrent overlapping byte producers are unsupported");
    if (!owner->second.next_write) throw std::overflow_error("Byte write incarnation exhausted");
    Preserve(state, owner);
    void* storage = ChargedNativeMetadataAllocate(sizeof(PendingBytes));
    PendingBytes* token = nullptr;
    try
    {
        token = new (storage) PendingBytes(owner, address, logicalBytes, physicalBytes, owner->second.next_write);
        // Any host OOM occurs before completed-domain invalidation or the actual
        // producer write. After reservation, completion inserts reserved nodes.
        auto split = ReservedByteNode();
        auto inserted = owner->second.pending_writes.insert(std::move(token->active));
        if (!inserted.inserted) throw std::logic_error("Byte reservation address conflict");
        token->counted = address < state.ignored_start || address >= state.ignored_end;
        if (token->counted) ++state.byte_writes_started;
        RetireCompletedByteRange(owner->second, address, physicalBytes, split);
        RetireNativeBackings(owner->second,address,physicalBytes);
        ++owner->second.next_write;
        pending_ = token;
        if (token->counted) ++state.live_reservations;
    }
    catch (...)
    {
        if (token) token->~PendingBytes();
        ChargedNativeMetadataRelease(storage); throw;
    }
}
namespace
{
void* RequireCompleteSerializedProducer(void* destination, std::size_t bytes)
{
    GameCompletedSpan span{};
    if (!bytes || !FindGameCompletedSpan(destination, bytes, span) || span.base != destination
        || span.bytes != bytes || FindGameByteDomain(destination, bytes) != GameByteDomain::WiiSerialized)
        throw std::invalid_argument("In-place rewrite must cover one complete serialized producer extent");
    return destination;
}
}
GameByteWriteReservation::GameByteWriteReservation(void* destination, std::size_t logicalBytes,
                                                 GameByteInPlaceRewrite)
    : GameByteWriteReservation(RequireCompleteSerializedProducer(destination, logicalBytes), logicalBytes)
{
    auto& token = *static_cast<PendingBytes*>(pending_);
    const auto address = reinterpret_cast<std::uintptr_t>(destination);
    if (!token.has_prior_origin || token.prior_origin.logical_base != address
        || token.prior_origin.logical_bytes != logicalBytes)
        throw std::logic_error("In-place rewrite lost its validated serialized producer");
    token.preserve_origin = true;
}
GameByteWriteReservation::~GameByteWriteReservation() { Reset(); }
GameByteWriteReservation::GameByteWriteReservation(GameByteWriteReservation&& other) noexcept
    : pending_(std::exchange(other.pending_, nullptr)) {}
GameByteWriteReservation& GameByteWriteReservation::operator=(GameByteWriteReservation&& other) noexcept
{
    if (this != &other) { Reset(); pending_ = std::exchange(other.pending_, nullptr); }
    return *this;
}
void GameByteWriteReservation::Reset() noexcept
{
    if (!pending_) return;
    auto& token = *static_cast<PendingBytes*>(pending_);
    auto& state = State(); std::lock_guard lock(state.mutex);
    if (token.counted) --state.live_reservations;
    if (!token.completed.empty())
    {
        auto owner = state.records.find(token.allocation);
        if (owner != state.records.end() && owner->second.incarnation == token.incarnation)
        {
            auto active = owner->second.pending_writes.find(token.completed.key());
            if (active != owner->second.pending_writes.end() && active->second.tag == token.tag)
            {
                PreserveNoThrow(state, owner);
                owner->second.pending_writes.erase(active);
            }
        }
    }
    token.~PendingBytes(); ChargedNativeMetadataRelease(pending_); pending_ = nullptr;
}
void GameByteWriteReservation::Complete(GameByteDomain domain)
{
    if (domain != GameByteDomain::WiiSerialized && domain != GameByteDomain::NativeHeader
        && domain != GameByteDomain::NativePayload) throw std::invalid_argument("Unknown byte domain");
    if (!pending_) throw std::logic_error("Byte reservation is inactive");
    auto& token = *static_cast<PendingBytes*>(pending_);
    if (token.completed.empty()) throw std::logic_error("Byte reservation completed twice");
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto owner = state.records.find(token.allocation);
    if (owner == state.records.end() || owner->second.incarnation != token.incarnation)
        throw std::invalid_argument("Byte write belongs to a retired allocation");
    const auto address = token.completed.key();
    auto active = owner->second.pending_writes.find(address);
    if (active == owner->second.pending_writes.end() || active->second.tag != token.tag
        || Containing(state.records, address, active->second.bytes) != owner)
        throw std::invalid_argument("Byte write source ownership changed");
    ValidateMemoryExtent(owner->second,address,active->second.bytes);
    if(token.memory_incarnation) {
        auto memory=owner->second.memory_storage.find(token.memory_base);
        if(memory==owner->second.memory_storage.end() || memory->second.incarnation!=token.memory_incarnation)
            throw std::invalid_argument("Byte producer MEM child was freed or reused");
    }
    ValidateGraphicsExtent(owner->second, address, active->second.bytes);
    if (token.graphics_incarnation)
    {
        auto graphics = owner->second.graphics_storage.find(token.graphics_base);
        if (graphics == owner->second.graphics_storage.end()
            || graphics->second.incarnation != token.graphics_incarnation)
            throw std::invalid_argument("Byte write graphics storage was retired or reused");
    }
    Preserve(state, owner);
    auto& complete = token.completed.mapped();
    complete.domain = domain;
    if ((domain != GameByteDomain::WiiSerialized || token.preserve_origin) && token.has_prior_origin)
    {
        complete.logical_base = token.prior_origin.logical_base;
        complete.logical_bytes = token.prior_origin.logical_bytes;
        complete.logical_tag = token.prior_origin.logical_tag;
    }
    auto inserted = owner->second.byte_spans.insert(std::move(token.completed));
    if (!inserted.inserted)
    {
        token.completed = std::move(inserted.node);
        throw std::logic_error("Completed byte domain address conflict");
    }
    owner->second.pending_writes.erase(active);
}
GameNativeBackingReservation::GameNativeBackingReservation(const void* source,std::size_t sourceBytes,
                                                         std::size_t nativeBytes) : pending_(nullptr) {
    if(!sourceBytes || !nativeBytes)throw std::invalid_argument("Native backing requires positive real extents");
    auto& state=State();std::lock_guard lock(state.mutex);
    const auto address=reinterpret_cast<std::uintptr_t>(source);
    auto owner=Containing(state.records,address,sourceBytes);
    ByteSpan origin{};
    if(owner!=state.records.end())ValidateMemoryExtent(owner->second,address,sourceBytes);
    if(owner==state.records.end() || !Completed(owner->second,address,sourceBytes,origin))
        throw std::invalid_argument("Native backing has no completed source allocation");
    auto domain=owner->second.byte_spans.upper_bound(address);
    if(domain==owner->second.byte_spans.begin())throw std::invalid_argument("Native backing lacks a serialized domain");
    --domain;
    if(!Contains(domain->first,domain->second.bytes,address,sourceBytes) || domain->second.domain!=GameByteDomain::WiiSerialized)
        throw std::invalid_argument("Native backing requires one genuine serialized source extent");
    if(owner->second.native_backings.find(address)!=owner->second.native_backings.end())throw std::logic_error("Source registry backing already expanded");
    void* storage=ChargedNativeMetadataAllocate(sizeof(PendingNativeBacking));
    try {pending_=new(storage) PendingNativeBacking(owner,address,sourceBytes,nativeBytes,origin.logical_tag);}
    catch(...) {ChargedNativeMetadataRelease(storage);throw;}
}
GameNativeBackingReservation::~GameNativeBackingReservation() {
    if(pending_) {
        static_cast<PendingNativeBacking*>(pending_)->~PendingNativeBacking();
        ChargedNativeMetadataRelease(pending_);
    }
}
void* GameNativeBackingReservation::Data() const noexcept {
    auto* token=static_cast<PendingNativeBacking*>(pending_);
    return token && !token->record.empty()?token->record.mapped().data:nullptr;
}
void GameNativeBackingReservation::Commit() {
    if(!pending_)throw std::logic_error("Native backing reservation is inactive");
    auto& token=*static_cast<PendingNativeBacking*>(pending_);
    if(token.record.empty())throw std::logic_error("Native backing committed twice");
    auto& state=State();std::lock_guard lock(state.mutex);
    auto owner=state.records.find(token.allocation);
    ByteSpan origin{};
    if(owner==state.records.end() || owner->second.incarnation!=token.incarnation
        || Containing(state.records,token.record.key(),token.record.mapped().source_bytes)!=owner
        || !Completed(owner->second,token.record.key(),token.record.mapped().source_bytes,origin)
        || origin.logical_tag!=token.record.mapped().logical_tag)
        throw std::invalid_argument("Expanded backing belongs to a retired or overwritten source incarnation");
    // A native conversion preserves the logical source tag. Recheck the raw
    // domain before publication so that pending expansion cannot revive a view
    // derived from bytes that have since been converted.
    auto domain=owner->second.byte_spans.upper_bound(token.record.key());
    if(domain==owner->second.byte_spans.begin())
        throw std::invalid_argument("Expanded backing lost its serialized source domain");
    --domain;
    if(!Contains(domain->first,domain->second.bytes,token.record.key(),token.record.mapped().source_bytes)
        || domain->second.domain!=GameByteDomain::WiiSerialized)
        throw std::invalid_argument("Expanded backing requires unchanged serialized source bytes");
    // Allocate the index node before publication; nothing below can fail.
    const auto nativeKey=reinterpret_cast<std::uintptr_t>(token.record.mapped().data);
    const bool indexed=token.record.mapped().bytes!=0;
    NativeBackingIndex reserved;
    if(indexed)reserved.emplace(nativeKey,NativeIndexEntry{token.record.key(),nullptr});
    if(indexed && state.native_index.count(nativeKey))
        throw std::logic_error("Expanded backing storage is already indexed");
    auto inserted=owner->second.native_backings.insert(std::move(token.record));
    if(!inserted.inserted) {
        token.record=std::move(inserted.node);
        throw std::logic_error("Expanded source backing address conflict");
    }
    if(indexed) {
        auto node=reserved.extract(nativeKey);
        node.mapped().backing=&inserted.position->second;
        state.native_index.insert(std::move(node));
        inserted.position->second.index=&state.native_index;
    }
}
namespace {
// The committed backing whose native storage contains [address, address+count),
// with its source key; {0, nullptr} if none.
std::pair<std::uintptr_t,const NativeBacking*> IndexedNativeBacking(const Registry& state,
    std::uintptr_t address, std::size_t count)
{
    auto entry=state.native_index.upper_bound(address);
    if(entry==state.native_index.begin())return {0,nullptr};
    --entry;
    const auto* backing=entry->second.backing;
    if(!Contains(entry->first,backing->bytes,address,count))return {0,nullptr};
    return {entry->second.source,backing};
}
// Whether this record's backing map holds exactly this backing at source.
bool HoldsBacking(const Allocation& owner,std::uintptr_t source,const NativeBacking* backing)
{
    auto held=owner.native_backings.find(source);
    return held!=owner.native_backings.end() && &held->second==backing;
}
}
bool FindGameNativeBacking(const void* source,std::size_t sourceBytes,GameNativeBackingSpan& result) {
    auto& state=State();std::lock_guard lock(state.mutex);
    auto address=reinterpret_cast<std::uintptr_t>(source);
    auto owner=Containing(state.records,address,sourceBytes);
    if(owner==state.records.end())return false;
    auto backing=owner->second.native_backings.find(address);
    ByteSpan origin{};
    if(backing==owner->second.native_backings.end() || backing->second.source_bytes!=sourceBytes
        || !Completed(owner->second,address,sourceBytes,origin) || origin.logical_tag!=backing->second.logical_tag)return false;
    result={backing->second.data,backing->second.bytes,Describe(owner)};return true;
}
bool FindGameNativeBackingSource(const void* native, std::size_t nativeBytes,
    const void* sourceProbe, std::size_t sourceProbeBytes,
    GameNativeBackingSourceSpan& result)
{
    result = {};
    if (!native || !nativeBytes || !sourceProbe || !sourceProbeBytes) return false;
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto probe = reinterpret_cast<std::uintptr_t>(sourceProbe);
    auto owner = Containing(state.records, probe, sourceProbeBytes);
    if (owner == state.records.end()) return false;
    const auto address = reinterpret_cast<std::uintptr_t>(native);
    // At most one backing contains the native bytes; it must be one of this
    // owner's backings and contain the probe.
    const auto [source, found] = IndexedNativeBacking(state, address, nativeBytes);
    if (!found || !HoldsBacking(owner->second, source, found)
        || !Contains(source, found->source_bytes, probe, sourceProbeBytes)) return false;
    const auto& backing = *found;
    ByteSpan origin{};
    if (Containing(state.records, source, backing.source_bytes) != owner
        || !Completed(owner->second, source, backing.source_bytes, origin)
        || origin.logical_tag != backing.logical_tag) return false;
    result = {reinterpret_cast<const void*>(source), backing.source_bytes,
              {backing.data, backing.bytes, Describe(owner)}};
    return true;
}
bool FindGameNativeBackingSource(const void* native, std::size_t nativeBytes,
    GameNativeBackingSourceSpan& result)
{
    result = {};
    if (!native || !nativeBytes) return false;
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto address = reinterpret_cast<std::uintptr_t>(native);
    // At most one backing contains the native bytes; it must be held by the
    // record containing its source range.
    const auto [source, found] = IndexedNativeBacking(state, address, nativeBytes);
    if (!found) return false;
    const auto& backing = *found;
    auto owner = Containing(state.records, source, backing.source_bytes);
    ByteSpan origin{};
    if (owner == state.records.end() || !HoldsBacking(owner->second, source, found)
        || !Completed(owner->second, source, backing.source_bytes, origin)
        || origin.logical_tag != backing.logical_tag) return false;
    ValidateMemoryExtent(owner->second, source, backing.source_bytes);
    result = {reinterpret_cast<const void*>(source), backing.source_bytes,
              {backing.data, backing.bytes, Describe(owner)}};
    return true;
}
bool FindGameNativeBackingForSource(const void* sourceProbe, std::size_t sourceProbeBytes,
    GameNativeBackingSourceSpan& result)
{
    result = {};
    if (!sourceProbe || !sourceProbeBytes) return false;
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto probe = reinterpret_cast<std::uintptr_t>(sourceProbe);
    auto owner = Containing(state.records, probe, sourceProbeBytes);
    if (owner == state.records.end()) return false;
    ValidateMemoryExtent(owner->second, probe, sourceProbeBytes);
    GameNativeBackingSourceSpan candidate{};
    for (const auto& entry : owner->second.native_backings)
    {
        const auto& backing = entry.second;
        if (!Contains(entry.first, backing.source_bytes, probe, sourceProbeBytes)) continue;
        ByteSpan origin{};
        if (Containing(state.records, entry.first, backing.source_bytes) != owner
            || !Completed(owner->second, entry.first, backing.source_bytes, origin)
            || origin.logical_tag != backing.logical_tag) return false;
        ValidateMemoryExtent(owner->second, entry.first, backing.source_bytes);
        if (candidate.source) return false;
        candidate = {reinterpret_cast<const void*>(entry.first), backing.source_bytes,
                     {backing.data, backing.bytes, Describe(owner)}};
    }
    if (!candidate.source) return false;
    result = candidate;
    return true;
}
std::uint32_t ReadGameChunkWord(const void* header, unsigned word)
{
    if (word > 1) throw std::invalid_argument("Chunk header has exactly two words");
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto address = reinterpret_cast<std::uintptr_t>(header);
    auto owner = Containing(state.records, address, 8);
    if (owner == state.records.end()) throw std::invalid_argument("Chunk has no live source allocation");
    ValidateMemoryExtent(owner->second,address,8);
    auto span = owner->second.byte_spans.upper_bound(address);
    if (span == owner->second.byte_spans.begin()) throw std::invalid_argument("Chunk header has no completed domain");
    --span;
    if (!Contains(span->first, span->second.bytes, address, 8))
        throw std::invalid_argument("Chunk header has no uniform eight-byte domain");
    const auto* bytes = static_cast<const unsigned char*>(header);
    const auto id = HeaderWord(bytes, span->second.domain);
    const auto size = HeaderWord(bytes + 4, span->second.domain);
    const auto extent = std::size_t(size) + 8;
    ValidateMemoryExtent(owner->second,address,extent);
    ByteSpan origin{};
    if (Containing(state.records, address, extent) != owner
        || !Completed(owner->second, address, extent, origin))
        throw std::invalid_argument("Authored chunk leaves completed logical source bytes");
    const auto bits = (id >> 24) & 15;
    const auto alignment = bits ? std::uintptr_t(1) << bits : std::uintptr_t(1);
    const auto payload = (address + 8 + alignment - 1) & ~(alignment - 1);
    if (payload - address - 8 > size) throw std::invalid_argument("Chunk alignment leaves raw extent");
    return word ? size : id;
}

GameHeapMetadataReservation::GameHeapMetadataReservation(const void* source,std::size_t sourceBytes,
                                                             std::size_t nativeBytes):pending_(nullptr) {
    if(!source || !sourceBytes || !nativeBytes)
        throw std::invalid_argument("MEM metadata requires a real positive source region");
    auto& state=State();std::lock_guard lock(state.mutex);
    const auto address=reinterpret_cast<std::uintptr_t>(source);
    auto parent=Containing(state.records,address,sourceBytes);
    if(parent==state.records.end())throw std::invalid_argument("MEM region has no live original allocation");
    void* storage=ChargedNativeMetadataAllocate(sizeof(PendingHeapMetadata));
    try {pending_=new(storage) PendingHeapMetadata(parent,address,sourceBytes,nativeBytes);}
    catch(...) {ChargedNativeMetadataRelease(storage);throw;}
}
GameHeapMetadataReservation::~GameHeapMetadataReservation() {
    if(pending_) {static_cast<PendingHeapMetadata*>(pending_)->~PendingHeapMetadata();ChargedNativeMetadataRelease(pending_);}
}
void* GameHeapMetadataReservation::Data() const noexcept {
    auto* token=static_cast<PendingHeapMetadata*>(pending_);
    return token && !token->record.empty()?token->record.mapped().data:nullptr;
}
void GameHeapMetadataReservation::Commit(const void* sourceOwner) {
    if(!pending_)throw std::logic_error("MEM metadata reservation is inactive");
    auto& token=*static_cast<PendingHeapMetadata*>(pending_);
    if(token.record.empty() || sourceOwner!=token.record.mapped().data)
        throw std::invalid_argument("MEM metadata requires its exact native header owner");
    auto& state=State();std::lock_guard lock(state.mutex);
    auto parent=state.records.find(token.allocation);
    const auto& h=token.record.mapped();
    if(parent==state.records.end() || parent->second.incarnation!=token.incarnation
        || Containing(state.records,h.source,h.source_bytes)!=parent)
        throw std::invalid_argument("MEM metadata source was retired or reused");
    for(const auto base:state.heap_owners) {
        const auto a=state.records.find(base);
        if(a==state.records.end())continue;
        for(const auto& [key,live]:a->second.heap_metadata) {
            if(live.source==h.source || (Overlaps(live.source,live.source_bytes,h.source,h.source_bytes)
                && !Contains(live.source,live.source_bytes,h.source,h.source_bytes)))
                throw std::invalid_argument("MEM metadata regions overlap or replace live child heaps");
        }
    }
    token.record.key()=reinterpret_cast<std::uintptr_t>(sourceOwner);
    Untracked(state,parent->first);
    state.heap_owners.insert(parent->first); // before the record: may throw; a spare owner is harmless
    auto inserted=parent->second.heap_metadata.insert(std::move(token.record));
    if(!inserted.inserted) {token.record=std::move(inserted.node);throw std::logic_error("MEM metadata owner conflict");}
}
bool FindGameHeapMetadata(const void* sourceOwner,GameHeapMetadataSpan& result) {
    auto& state=State();std::lock_guard lock(state.mutex);
    auto found=HeapOwner(state,sourceOwner);
    if(found.allocation==state.records.end())return false;
    result=DescribeHeap(found);return true;
}
bool FindGameHeapMetadataNative(const void* pointer,std::size_t bytes,GameHeapMetadataSpan& result) {
    if(!pointer || !bytes)return false;
    auto& state=State();std::lock_guard lock(state.mutex);
    const auto address=reinterpret_cast<std::uintptr_t>(pointer);
    for(const auto base:state.heap_owners) {
        auto a=state.records.find(base);
        if(a==state.records.end())continue;
        for(auto h=a->second.heap_metadata.begin();h!=a->second.heap_metadata.end();++h)
            if(Contains(reinterpret_cast<std::uintptr_t>(h->second.data),h->second.bytes,address,bytes)) {
                result=DescribeHeap({a,h});return true;
            }
    }
    return false;
}
bool FindGameHeapMetadataSource(const void* pointer,std::size_t bytes,GameHeapMetadataSpan& result) {
    if(!pointer || !bytes)return false;
    auto& state=State();std::lock_guard lock(state.mutex);
    const auto address=reinterpret_cast<std::uintptr_t>(pointer);
    HeapFound found{state.records.end(),{}};std::size_t shortest=std::numeric_limits<std::size_t>::max();
    for(const auto base:state.heap_owners) {
        auto a=state.records.find(base);
        if(a==state.records.end())continue;
        for(auto h=a->second.heap_metadata.begin();h!=a->second.heap_metadata.end();++h)
            if(Contains(h->second.source,h->second.source_bytes,address,1) && h->second.source_bytes<shortest) {
                found={a,h};shortest=h->second.source_bytes;
            }
    }
    if(found.allocation==state.records.end())return false;
    if(!Contains(found.heap->second.source,found.heap->second.source_bytes,address,bytes))
        throw std::invalid_argument("MEM metadata query leaves its exact logical heap");
    result=DescribeHeap(found);return true;
}
void ValidateGameHeapMetadataRetirement(const void* sourceOwner) {
    auto& state=State();std::lock_guard lock(state.mutex);
    auto found=HeapOwner(state,sourceOwner);
    if(found.allocation==state.records.end())throw std::invalid_argument("MEM heap is unknown or retired");
    const auto& h=found.heap->second;
    ValidateHeapChildren(state,found,reinterpret_cast<const void*>(h.source),h.source_bytes);
    ValidateHeapStorageRetirement(found);
}
void ValidateGameHeapMetadataRangeRetirement(const void* sourceOwner,const void* base,std::size_t bytes) {
    auto& state=State();std::lock_guard lock(state.mutex);
    auto found=HeapOwner(state,sourceOwner);
    if(found.allocation==state.records.end())throw std::invalid_argument("MEM heap is unknown or retired");
    if(!Contains(found.heap->second.source,found.heap->second.source_bytes,reinterpret_cast<std::uintptr_t>(base),bytes))
        throw std::invalid_argument("MEM free leaves its actual heap backing");
    ValidateHeapChildren(state,found,base,bytes);
}
void RetireGameHeapMetadata(const void* sourceOwner) {
    auto& state=State();std::lock_guard lock(state.mutex);
    auto found=HeapOwner(state,sourceOwner);
    if(found.allocation==state.records.end())throw std::invalid_argument("MEM heap is unknown or retired");
    const auto& h=found.heap->second;
    ValidateHeapChildren(state,found,reinterpret_cast<const void*>(h.source),h.source_bytes);
    ValidateHeapStorageRetirement(found);
    Preserve(state,found.allocation);
    Untracked(state,found.allocation->first);
    auto& parent=found.allocation->second;
    for(auto i=parent.memory_storage.begin();i!=parent.memory_storage.end();) {
        auto current=i++;
        if(current->second.owner==sourceOwner)RetireMemory(parent,current);
    }
    parent.heap_metadata.erase(found.heap);
    if(parent.heap_metadata.empty())state.heap_owners.erase(found.allocation->first);
}

GameMemoryStorageReservation::GameMemoryStorageReservation(const void* sourceOwner,std::size_t bytes):pending_(nullptr) {
    auto& state=State();std::lock_guard lock(state.mutex);
    auto projected=HeapOwner(state,sourceOwner);
    auto parent=projected.allocation!=state.records.end()?projected.allocation:
        Containing(state.records,reinterpret_cast<std::uintptr_t>(sourceOwner),1);
    if(parent==state.records.end())throw std::invalid_argument("MEM heap has no live original backing allocation");
    if(!state.next_memory_incarnation)throw std::overflow_error("MEM storage incarnation exhausted");
    void* storage=ChargedNativeMetadataAllocate(sizeof(PendingMemoryStorage));
    try {pending_=new(storage) PendingMemoryStorage(parent,sourceOwner,bytes,state.next_memory_incarnation++);}
    catch(...) {ChargedNativeMetadataRelease(storage);throw;}
}
GameMemoryStorageReservation::~GameMemoryStorageReservation() {
    if(!pending_)return;
    static_cast<PendingMemoryStorage*>(pending_)->~PendingMemoryStorage();ChargedNativeMetadataRelease(pending_);
}
void GameMemoryStorageReservation::Commit(void* pointer) {
    auto& token=*static_cast<PendingMemoryStorage*>(pending_);
    if(token.record.empty())throw std::logic_error("MEM storage committed twice");
    const auto address=reinterpret_cast<std::uintptr_t>(pointer),bytes=token.record.mapped().bytes;
    auto& state=State();std::lock_guard lock(state.mutex);
    auto parent=state.records.find(token.allocation);
    if(parent==state.records.end() || parent->second.incarnation!=token.incarnation
        || Containing(state.records,address,bytes?bytes:1)!=parent)
        throw std::invalid_argument("MEM allocation left its genuine source heap backing");
    for(const auto& [base,span]:parent->second.memory_storage)
        if(base==address || Overlaps(base,span.bytes,address,bytes))
            throw std::invalid_argument("MEM allocation overlaps another live child");
    for(const auto& [base,span]:parent->second.graphics_storage)
        if(Overlaps(base,span.bytes,address,bytes))throw std::invalid_argument("MEM allocation overlaps live graphics storage");
    for(const auto& [base,span]:parent->second.pending_writes)
        if(Overlaps(base,span.bytes,address,bytes))throw std::invalid_argument("MEM allocation overlaps unfinished producer");
    Preserve(state,parent);
    RetireByteRange(parent->second,address,bytes,token.split);
    RetireNativeBackings(parent->second,address,bytes);
    token.record.key()=address;
    auto inserted=parent->second.memory_storage.insert(std::move(token.record));
    if(!inserted.inserted)throw std::logic_error("MEM storage address conflict");
}
bool FindGameMemoryStorage(const void* pointer,std::size_t bytes,GameMemoryStorageSpan& result) {
    result={};if(!bytes)return false;
    auto& state=State();std::lock_guard lock(state.mutex);const auto address=reinterpret_cast<std::uintptr_t>(pointer);
    auto parent=Containing(state.records,address,bytes);if(parent==state.records.end())return false;
    auto child=ContainingMemory(parent->second,address,bytes);if(child==parent->second.memory_storage.end())return false;
    result={reinterpret_cast<const void*>(child->first),child->second.bytes,child->second.owner,Describe(parent),child->second.incarnation};return true;
}
void RetireGameMemoryStorage(const void* sourceOwner,const void* pointer) {
    auto& state=State();std::lock_guard lock(state.mutex);const auto address=reinterpret_cast<std::uintptr_t>(pointer);
    auto parent=Containing(state.records,address,1);
    if(parent==state.records.end())throw std::invalid_argument("MEM free lost its actual original backing");
    auto child=parent->second.memory_storage.find(address);
    if(child==parent->second.memory_storage.end() || child->second.owner!=sourceOwner)
        throw std::invalid_argument("MEM free requires its exact live source heap child");
    Preserve(state,parent);
    RetireMemory(parent->second,child);
}
void RetireGameMemoryStorageOwner(const void* sourceOwner) {
    auto& state=State();std::lock_guard lock(state.mutex);
    for(auto& [base,parent]:state.records) {
        for(auto child=parent.memory_storage.begin();child!=parent.memory_storage.end();) {
            auto current=child++;
            if(current->second.owner!=sourceOwner)continue;
            Preserve(state,base,parent);
            RetireMemory(parent,current);
        }
    }
}

GameGraphicsStorageReservation::GameGraphicsStorageReservation(std::size_t bytes) : pending_(nullptr)
{
    if (!bytes) return;
    auto& state = State();
    std::uint64_t incarnation;
    {
        std::lock_guard lock(state.mutex);
        if (!state.next_graphics_incarnation) throw std::overflow_error("Graphics storage incarnation exhausted");
        incarnation = state.next_graphics_incarnation++;
    }
    void* storage = ChargedNativeMetadataAllocate(sizeof(PendingGraphicsStorage));
    try { pending_ = new (storage) PendingGraphicsStorage(bytes, incarnation); }
    catch (...) { ChargedNativeMetadataRelease(storage); throw; }
}
GameGraphicsStorageReservation::~GameGraphicsStorageReservation()
{
    if (!pending_) return;
    static_cast<PendingGraphicsStorage*>(pending_)->~PendingGraphicsStorage();
    ChargedNativeMetadataRelease(pending_);
}
void GameGraphicsStorageReservation::Commit(void* pointer)
{
    if (!pending_) return; // A source zero-size request is not a positive span.
    auto& pending = *static_cast<PendingGraphicsStorage*>(pending_);
    if (pending.record.empty()) throw std::logic_error("Graphics storage committed twice");
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    const auto bytes = pending.record.mapped().bytes;
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto owner = Containing(state.records, address, bytes);
    if (owner == state.records.end()) throw std::invalid_argument("Graphics storage has no real allocation owner");
    ValidateMemoryExtent(owner->second,address,bytes);
    // Every span passed this check when inserted and a rewind only flags
    // spans, so spans never overlap: the met spans are the predecessor, if it
    // intersects, and those starting inside the new range. Only storage left
    // above an original pool rewind may be met; the pool now reuses it.
    auto& spans = owner->second.graphics_storage;
    auto first = spans.lower_bound(address);
    if (first != spans.begin() && Overlaps(std::prev(first)->first, std::prev(first)->second.bytes, address, bytes))
        --first;
    auto last = first;
    auto retireBase = address, retireEnd = address + bytes;
    for (; last != spans.end() && last->first < address + bytes; ++last)
    {
        if (!last->second.rewound) throw std::invalid_argument("Graphics suballocation overlaps live source storage");
        if (last->first < retireBase) retireBase = last->first;
        if (last->first + last->second.bytes > retireEnd) retireEnd = last->first + last->second.bytes;
    }
    Preserve(state, owner);
    // Evicted rewound storage takes its stale completed bytes with it. The
    // union is contiguous, so the one reserved split node still suffices.
    RetireByteRange(owner->second, retireBase, retireEnd - retireBase, pending.split);
    spans.erase(first, last);
    pending.record.key() = address;
    auto inserted = owner->second.graphics_storage.insert(std::move(pending.record));
    if (!inserted.inserted) throw std::logic_error("Graphics suballocation address conflict");
}
GameGraphicsRetirementReservation::GameGraphicsRetirementReservation() : pending_(nullptr)
{
    void* storage = ChargedNativeMetadataAllocate(sizeof(PendingGraphicsRetirement));
    try { pending_ = new (storage) PendingGraphicsRetirement; }
    catch (...) { ChargedNativeMetadataRelease(storage); throw; }
}
GameGraphicsRetirementReservation::~GameGraphicsRetirementReservation()
{
    static_cast<PendingGraphicsRetirement*>(pending_)->~PendingGraphicsRetirement();
    ChargedNativeMetadataRelease(pending_);
}
namespace
{
void RetireGraphicsRange(void* pending_, const void* pointer, std::size_t bytes, bool keepRewound)
{
    if (!bytes) return;
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto owner = Containing(state.records, address, bytes);
    if (owner == state.records.end()) throw std::invalid_argument("Graphics rewind has no real allocation backing");
    ValidateMemoryExtent(owner->second,address,bytes);
    auto& spans = owner->second.graphics_storage;
    auto first = spans.lower_bound(address);
    auto last = spans.lower_bound(address + bytes);
    // Graphics storage is disjoint, including records kept by a pool rewind.
    // Only the predecessor and starts inside this range can intersect it.
    auto check = first;
    if (check != spans.begin()) --check;
    for (; check != last; ++check)
        if (Overlaps(check->first, check->second.bytes, address, bytes)
            && !Contains(address, bytes, check->first, check->second.bytes))
            throw std::invalid_argument("Graphics rewind cuts through a live source suballocation");
    Preserve(state, owner);
    auto& pending = *static_cast<PendingGraphicsRetirement*>(pending_);
    RetireByteRange(owner->second, address, bytes, pending.split);
    if (!keepRewound) { spans.erase(first, last); return; }
    // The original pool only moves its top; memory and incarnations remain.
    for (; first != last; ++first) first->second.rewound = true;
}
}
void GameGraphicsRetirementReservation::Commit(const void* pointer, std::size_t bytes)
{
    RetireGraphicsRange(pending_, pointer, bytes, false);
}
void GameGraphicsRetirementReservation::CommitRewind(const void* pointer, std::size_t bytes)
{
    RetireGraphicsRange(pending_, pointer, bytes, true);
}
bool FindGameGraphicsStorage(const void* pointer, std::size_t bytes, GameGraphicsStorageSpan& result)
{
    if (!bytes) return false;
    auto& state = State(); std::lock_guard lock(state.mutex);
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    auto owner = Containing(state.records, address, bytes);
    if (owner == state.records.end()) return false;
    auto graphics = ContainingGraphics(owner->second, address, bytes);
    if (graphics == owner->second.graphics_storage.end()) return false;
    result = DescribeGraphics(owner, graphics); return true;
}
void PublishGameGraphicsNativeBytes(const void* base, const void* writtenEnd)
{
    if (!base && !writtenEnd) return;
    const auto address = reinterpret_cast<std::uintptr_t>(base);
    const auto end = reinterpret_cast<std::uintptr_t>(writtenEnd);
    if (end < address) throw std::invalid_argument("Native graphics writer cursor precedes its source base");
    const auto count = end - address;
    if (!count) return;
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto owner = Containing(state.records, address, count);
    if (owner == state.records.end()) throw std::invalid_argument("Native stream has no real allocation backing");
    ValidateMemoryExtent(owner->second,address,count);
    auto graphics = owner->second.graphics_storage.find(address);
    if (graphics == owner->second.graphics_storage.end() || count > graphics->second.bytes)
        throw std::invalid_argument("Native stream exceeds its exact source suballocation");
    for (const auto& [activeBase, active] : owner->second.pending_writes)
        if (Overlaps(activeBase, active.bytes, address, count))
            throw std::invalid_argument("Native stream overlaps an unfinished source byte producer");
    const ByteSpan ready{count, GameByteDomain::NativePayload, address, count, graphics->second.incarnation, true};
    Preserve(state, owner);
    auto& prepared = graphics->second.native_publication;
    if (!prepared.empty())
    {
        // This exact graphics child has not previously published native bytes.
        // Its registration retired crossing parent domains; later producers
        // are bounded by ValidateGraphicsExtent. Repeated native publication
        // can overlap byte spans inside OTHER children, so this is not a
        // general assertion that every completed byte span is disjoint.
        auto& completed = owner->second.byte_spans;
        const auto next = completed.lower_bound(address);
        if (next != completed.begin())
        {
            const auto prior = std::prev(next);
            if (Overlaps(prior->first, prior->second.bytes, address, count))
                throw std::invalid_argument("Native stream publication overlaps another completed producer");
        }
        if (next != completed.end() && Overlaps(next->first, next->second.bytes, address, count))
            throw std::invalid_argument("Native stream publication overlaps another completed producer");
        prepared.key() = address; prepared.mapped() = ready;
        auto inserted = owner->second.byte_spans.insert(std::move(prepared));
        if (!inserted.inserted) throw std::logic_error("Native stream publication address conflict");
    }
    else
    {
        auto old = owner->second.byte_spans.find(address);
        if (old == owner->second.byte_spans.end() || !old->second.graphics_native
            || old->second.logical_tag != ready.logical_tag
            || old->second.domain != GameByteDomain::NativePayload)
            throw std::invalid_argument("Native stream publication was replaced by another producer");
        old->second = ready; // Original repeated End/continued cursor writes are not forbidden.
    }
}
void RegisterGameGraphicsArray(const void* pointer, std::size_t bytes)
{
    if (!bytes) return;
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto owner = Containing(state.records, address, bytes);
    if (owner == state.records.end()) throw std::invalid_argument("Vertex stream has no real allocation owner");
    ValidateMemoryExtent(owner->second, address, bytes);
    auto graphics = ContainingGraphics(owner->second, address, bytes);
    if (graphics == owner->second.graphics_storage.end())
        throw std::invalid_argument("Vertex stream has no exact source graphics storage");
    ByteSpan completed{};
    if (!Completed(owner->second, address, bytes, completed)
        || (completed.domain != GameByteDomain::WiiSerialized && completed.domain != GameByteDomain::NativePayload))
        throw std::invalid_argument("Vertex stream leaves its completed original payload");
    Preserve(state, owner);
    auto& bounds = graphics->second.array_bounds;
    auto next = bounds.lower_bound(address);
    if (next != bounds.end() && next->first == address)
    {
        if (SameArrayOrigin(next->second, completed))
        {
            // Equal-base aliases retain the enclosing authored extent. No
            // source packet is forbidden or given an arbitrary native size.
            if (next->second.bytes >= bytes) return;
        }
        next->second = {bytes, completed.logical_base, completed.logical_bytes,
                        completed.logical_tag, completed.domain};
        graphics->second.array_aliases = true;
        return;
    }
    bool aliases = graphics->second.array_aliases;
    if (next != bounds.end() && Overlaps(address, bytes, next->first, next->second.bytes)) aliases = true;
    if (next != bounds.begin())
    {
        auto prior = next; --prior;
        if (Overlaps(address, bytes, prior->first, prior->second.bytes))
            aliases = true;
    }
    bounds.emplace(address, GraphicsArrayBound{bytes, completed.logical_base, completed.logical_bytes,
                                              completed.logical_tag, completed.domain});
    graphics->second.array_aliases = aliases;
}
GameGraphicsArraySpan ResolveGameGraphicsArray(const void* pointer)
{
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    auto& state = State(); std::lock_guard lock(state.mutex);
    auto owner = Containing(state.records, address, 1);
    if (owner == state.records.end()) throw std::invalid_argument("GX array has no real allocation backing");
    auto graphics = ContainingGraphics(owner->second, address, 1);
    if (graphics == owner->second.graphics_storage.end())
        throw std::invalid_argument("GX array has no exact source suballocation");
    auto span = owner->second.byte_spans.upper_bound(address);
    if (span == owner->second.byte_spans.begin()) throw std::invalid_argument("GX array producer has not completed");
    --span;
    if (!Contains(span->first, span->second.bytes, address, 1))
        throw std::invalid_argument("GX array bytes have no completed explicit domain");
    const auto domain = span->second.domain;
    if (domain != GameByteDomain::NativePayload && domain != GameByteDomain::WiiSerialized)
        throw std::invalid_argument("Chunk header bytes are not a GX array domain");
    auto bytes = graphics->second.bytes - (address - graphics->first);
    const auto domainBytes = span->second.bytes - (address - span->first);
    if (domainBytes < bytes) bytes = domainBytes;
    const auto logicalBytes = span->second.logical_bytes - (address - span->second.logical_base);
    if (logicalBytes < bytes) bytes = logicalBytes;
    const auto& bounds = graphics->second.array_bounds;
    if (!bounds.empty())
    {
        auto array = bounds.upper_bound(address);
        std::size_t arrayBytes = 0;
        while (array != bounds.begin())
        {
            --array;
            if (Contains(array->first, array->second.bytes, address, 1)
                && SameArrayOrigin(array->second, span->second))
            {
                const auto remaining = array->second.bytes - (address - array->first);
                if (remaining > arrayBytes) arrayBytes = remaining;
            }
            if (!graphics->second.array_aliases) break;
        }
        // A new raw producer or changed scalar domain must not inherit old
        // asset bounds, even if the graphics address/incarnation is unchanged.
        if (arrayBytes && arrayBytes < bytes) bytes = arrayBytes;
    }
    if (Containing(state.records, address, bytes) != owner)
        throw std::invalid_argument("GX array crosses a live nested allocation");
    ValidateMemoryExtent(owner->second,address,bytes);
    ByteSpan origin{};
    if (!Completed(owner->second, address, bytes, origin))
        throw std::invalid_argument("GX array exceeds actual completed logical source bytes");
    // Query the actual native scalar representation, never the plausibility of
    // asset bytes. Keep the existing C++17 metadata consumer ABI supported.
    const std::uint16_t nativeOne = 1;
    unsigned char nativeBytes[sizeof(nativeOne)];
    std::memcpy(nativeBytes, &nativeOne, sizeof(nativeBytes));
    const bool little = domain == GameByteDomain::NativePayload && nativeBytes[0] == 1;
    return {pointer, bytes, little, DescribeGraphics(owner, graphics)};
}
MemoryAllocator* FindGameAllocationOwner(const void* pointer)
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    auto found = state.records.find(reinterpret_cast<std::uintptr_t>(pointer));
    return found == state.records.end() ? nullptr : found->second.owner;
}
void ValidateGameAllocationFree(MemoryAllocator& owner, const void* pointer)
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    auto found = state.records.find(reinterpret_cast<std::uintptr_t>(pointer));
    if (found == state.records.end())
        throw std::invalid_argument("Game free has no exact live allocation record");
    // A source allocator copy can free through the same arena snapshot. This
    // check does not make conflicting mutations of two copies safe or transfer
    // the original game ownership/lifetime to a different allocator object.
    if (found->second.arena != reinterpret_cast<std::uintptr_t>(owner.m_memory)
        || found->second.arena_bytes != owner.m_memory_size)
        throw std::invalid_argument("Game free uses a different allocator arena");
    ValidateNoLiveHeapMetadata(state,found->first,found->second.bytes);
}
void FinishGameAllocationFree(const void* pointer)
{
    auto& state = State();
    const MemoryAllocator* owner;
    unsigned long bytes;
    {
        std::lock_guard lock(state.mutex);
        auto address = reinterpret_cast<std::uintptr_t>(pointer);
        auto found = state.records.find(address);
        if (found == state.records.end())
            throw std::logic_error("Game free lost its native ownership record");
        owner = found->second.owner;
        bytes = found->second.bytes;
        if (state.checkpoint)
        {
            // Keep the record whole for a rollback, facts and all, unless it
            // holds nested allocations, native data, MEM headers or a device
            // lease, which cannot be undone.
            const Allocation& allocation = found->second;
            const auto next = std::next(found);
            const bool alone = next == state.records.end() || next->first >= address + bytes;
            if (alone && allocation.native_backings.empty() && allocation.heap_metadata.empty()
                && !allocation.device.data && !state.heap_owners.count(address))
            {
                state.journal.push_back({address, state.records.extract(found)});
            }
            else
            {
                state.journal.push_back({address, {}, true});
                EraseBackingRange(state, address, bytes);
            }
        }
        else
            EraseBackingRange(state, address, bytes);
    }
    NotifyAllocationObserver(false, pointer, bytes, owner);
}
void SetGameAllocationObserver(GameAllocationObserver observer) noexcept
{
    sAllocationObserver.store(observer, std::memory_order_release);
}
void BeginGameAllocationCheckpoint(bool (*keep)(std::uintptr_t address))
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    if (state.checkpoint) throw std::logic_error("Game allocation checkpoint already open");
    state.checkpoint = true;
    state.journal.clear();
    state.journal_base = 0;
    ++state.epoch;
    state.keep = keep;
    state.copies = state.untracked = state.failed_copies = 0;
    state.checkpoint_incarnation = state.next_incarnation;
}
namespace
{
// Expanded native data whose source bytes, as restored, no longer complete
// the producer it was made from: its consumer expands them again.
void DropStaleNativeBackings(Allocation& allocation)
{
    for (auto i = allocation.native_backings.begin(); i != allocation.native_backings.end();)
    {
        ByteSpan origin{};
        if (Completed(allocation, i->first, i->second.source_bytes, origin)
            && origin.logical_tag == i->second.logical_tag)
            ++i;
        else
            i = allocation.native_backings.erase(i);
    }
}
// Undoes the journal back to position (counted from Begin), newest first;
// returns the lossy frees.
std::size_t UndoJournal(Registry& state, std::size_t position, bool (*keep)(std::uintptr_t address))
{
    if (position < state.journal_base || position - state.journal_base > state.journal.size())
        throw std::logic_error("Game allocation mark outside the journal");
    const std::size_t first = position - state.journal_base;
    std::size_t lossy = 0;
    for (auto entry = state.journal.size(); entry-- > first;)
    {
        auto& undo = state.journal[entry];
        if (keep && keep(undo.key)) continue; // memory not restored: keep its records
        if (undo.facets)
        {
            auto found = state.records.find(undo.key);
            if (found == state.records.end())
            {
                ++lossy; // freed later by a free that could not be undone
                continue;
            }
            auto& allocation = found->second;
            allocation.byte_spans = std::move(undo.facets->byte_spans);
            allocation.pending_writes = std::move(undo.facets->pending_writes);
            allocation.graphics_storage = std::move(undo.facets->graphics_storage);
            allocation.memory_storage = std::move(undo.facets->memory_storage);
            DropStaleNativeBackings(allocation);
        }
        else if (undo.lossy)
            ++lossy;
        else if (undo.removed)
        {
            if (!state.records.insert(std::move(undo.removed)).inserted)
                throw std::logic_error("Rolled back free overlaps a live allocation");
        }
        else
        {
            auto found = state.records.find(undo.key);
            if (found != state.records.end()) EraseBackingRange(state, undo.key, found->second.bytes);
        }
    }
    state.journal.erase(state.journal.begin() + static_cast<std::ptrdiff_t>(first), state.journal.end());
    ++state.epoch; // changes from here copy again
    return lossy;
}
}
std::size_t RollbackGameAllocationCheckpoint(bool (*keep)(std::uintptr_t address))
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    if (!state.checkpoint) throw std::logic_error("No game allocation checkpoint to roll back");
    if (state.journal_base) throw std::logic_error("A trimmed checkpoint cannot return to its beginning");
    const std::size_t lossy = UndoJournal(state, 0, keep);
    state.next_incarnation = state.checkpoint_incarnation;
    state.keep = nullptr;
    state.checkpoint = false;
    return lossy;
}
GameAllocationMark MarkGameAllocationCheckpoint()
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    if (!state.checkpoint) throw std::logic_error("No game allocation checkpoint to mark");
    ++state.epoch; // the first change from here copies an allocation's facts
    return {state.journal_base + state.journal.size(), state.next_incarnation};
}
void TrimGameAllocationCheckpoint(const GameAllocationMark& oldest)
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    if (!state.checkpoint) throw std::logic_error("No game allocation checkpoint to trim");
    if (oldest.position <= state.journal_base) return;
    const std::size_t count = oldest.position - state.journal_base;
    if (count > state.journal.size()) throw std::logic_error("Game allocation mark beyond the journal");
    state.journal.erase(state.journal.begin(), state.journal.begin() + static_cast<std::ptrdiff_t>(count));
    state.journal_base = oldest.position;
}
GameAllocationCheckpointStats CurrentGameAllocationCheckpointStats()
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    return {state.copies, state.journal.size(), state.untracked, state.failed_copies};
}
std::size_t RollbackGameAllocationCheckpointTo(const GameAllocationMark& mark, bool (*keep)(std::uintptr_t address))
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    if (!state.checkpoint) throw std::logic_error("No game allocation checkpoint to roll back");
    const std::size_t lossy = UndoJournal(state, mark.position, keep);
    state.next_incarnation = mark.incarnation;
    return lossy;
}
void IgnoreGameByteProducersIn(const void* start, std::size_t bytes)
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    state.ignored_start = reinterpret_cast<std::uintptr_t>(start);
    state.ignored_end = state.ignored_start + bytes;
}
GameByteProducers CurrentGameByteProducers()
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    return {static_cast<std::size_t>(state.live_reservations), state.byte_writes_started};
}
void EndGameAllocationCheckpoint()
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    state.journal.clear();
    state.journal_base = 0;
    state.keep = nullptr;
    state.checkpoint = false;
}
void DiscardGameAllocatorRecords(MemoryAllocator& owner)
{
    auto& state = State();
    std::lock_guard lock(state.mutex);
    // Preflight all affected regions before retiring any unrelated record.
    for(const auto& [base,allocation]:state.records)
        if(allocation.owner==&owner)ValidateNoLiveHeapMetadata(state,base,allocation.bytes);
    Untracked(state,reinterpret_cast<std::uintptr_t>(owner.m_memory)); // records erased outside the journal
    // Initialize replaces the original free-list backing. Walk without holding
    // iterators across descendant retirement; reset is infrequent and allocates
    // no native metadata.
    for (;;)
    {
        auto found = state.records.begin();
        while (found != state.records.end() && found->second.owner != &owner) ++found;
        if (found == state.records.end()) break;
        EraseBackingRange(state, found->first, found->second.bytes);
    }
}
void FreeGameAllocation(void* pointer)
{
    if (!pointer) return;
    auto* owner = FindGameAllocationOwner(pointer);
    if (!owner) throw std::invalid_argument("nlFree has no exact live game allocation owner");
    owner->Free(pointer);
}
}
