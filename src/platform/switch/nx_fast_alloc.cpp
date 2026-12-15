#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <reent.h>

extern "C" {
void* __real__malloc_r(struct _reent* r, std::size_t size);
void __real__free_r(struct _reent* r, void* ptr);
void* __real__calloc_r(struct _reent* r, std::size_t n, std::size_t elemSize);
void* __real__realloc_r(struct _reent* r, void* ptr, std::size_t size);
void* __real__memalign_r(struct _reent* r, std::size_t align, std::size_t size);
std::size_t __real__malloc_usable_size_r(struct _reent* r, void* ptr);
}

namespace {

constexpr std::size_t kPageSize = 64 * 1024; // 64 KiB
constexpr std::size_t kMaxPages = 1024;      // 64 MiB arena
constexpr std::size_t kArenaSize = kPageSize * kMaxPages;

constexpr std::uint8_t kSkippedSearches = 63;

constexpr std::size_t kNumClasses = 16;
constexpr std::uint16_t kClassSizes[kNumClasses] = {
    16, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096
};

struct alignas(64) PageHeader {
    std::atomic<void*> remoteFree;
    std::uint32_t ownerTid;
    std::uint16_t sizeClass;
    std::uint16_t blockSize;
    PageHeader* nextOwned;
};
static_assert(sizeof(PageHeader) == 64);

struct ThreadHeap {
    std::uint32_t tid;
    std::uint32_t inNewlib; // Calls of this thread inside NewlibHeapOnly
    void* freeHead[kNumClasses];
    PageHeader* ownedPages[kNumClasses];
    std::uint8_t searchesToSkip[kNumClasses]; // Only once the pool is full
};

__thread ThreadHeap tHeap{};

std::uintptr_t g_arenaBase = 0;
std::atomic<bool> g_arenaReady{false};
std::atomic<std::uint32_t> g_nextPage{0};
std::atomic<std::uint32_t> g_nextTid{1};

// newlib's memalign and calloc ask malloc for a block and then use the chunk
// header in front of it. Their malloc is wrapped too, and a pool block has no
// header: its neighbour's last bytes would be read and overwritten as one. While
// they run, this thread's blocks come from newlib's heap.
class NewlibHeapOnly {
public:
    NewlibHeapOnly() noexcept { ++tHeap.inNewlib; }
    ~NewlibHeapOnly() { --tHeap.inNewlib; }
    NewlibHeapOnly(const NewlibHeapOnly&) = delete;
    NewlibHeapOnly& operator=(const NewlibHeapOnly&) = delete;
};

inline std::uint32_t EnsureTid() noexcept {
    std::uint32_t tid = tHeap.tid;
    if (!tid) {
        tid = g_nextTid.fetch_add(1, std::memory_order_relaxed);
        if (tid == 0) tid = g_nextTid.fetch_add(1, std::memory_order_relaxed);
        tHeap.tid = tid;
    }
    return tid;
}

inline int PickSizeClass(std::size_t size, std::size_t align) noexcept {
    if (size == 0) size = 1;
    if (align < 16) align = 16;
    const std::size_t mask = align - 1;
    for (int i = 0; i < static_cast<int>(kNumClasses); ++i) {
        const std::size_t bs = kClassSizes[i];
        if (bs >= size && (bs & mask) == 0) return i;
    }
    return -1;
}

inline bool InArena(const void* ptr) noexcept {
    const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(ptr);
    return g_arenaReady.load(std::memory_order_acquire) && (addr - g_arenaBase) < kArenaSize;
}

inline PageHeader* PageFor(const void* ptr) noexcept {
    const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(ptr);
    return reinterpret_cast<PageHeader*>(addr & ~(kPageSize - 1u));
}

void* RefillClass(int sc) noexcept {
    const std::uint32_t tid = EnsureTid();

    // Once the pool is full, newlib's heap serves this class for a while after a
    // search of all its pages that found nothing.
    const bool full = g_nextPage.load(std::memory_order_relaxed) >= kMaxPages;
    if (full && tHeap.searchesToSkip[sc] != 0) {
        --tHeap.searchesToSkip[sc];
        return nullptr;
    }

    // First harvest any cross-thread frees returned to pages owned by this thread.
    for (PageHeader* p = tHeap.ownedPages[sc]; p != nullptr; p = p->nextOwned) {
        if (p->remoteFree.load(std::memory_order_relaxed) != nullptr) {
            void* list = p->remoteFree.exchange(nullptr, std::memory_order_acquire);
            if (list != nullptr) {
                void* tail = list;
                while (void* next = *reinterpret_cast<void**>(tail)) {
                    tail = next;
                }
                *reinterpret_cast<void**>(tail) = tHeap.freeHead[sc];
                tHeap.freeHead[sc] = *reinterpret_cast<void**>(list);
                return list;
            }
        }
    }

    if (full) {
        tHeap.searchesToSkip[sc] = kSkippedSearches;
        return nullptr;
    }

    // Grab a fresh 64 KiB page atomically.
    const std::uint32_t pageIdx = g_nextPage.fetch_add(1, std::memory_order_relaxed);
    if (pageIdx >= kMaxPages) {
        g_nextPage.store(kMaxPages, std::memory_order_relaxed);
        return nullptr;
    }

    auto* base = reinterpret_cast<std::uint8_t*>(g_arenaBase + std::uintptr_t(pageIdx) * kPageSize);
    auto* hdr = reinterpret_cast<PageHeader*>(base);
    const std::uint16_t bs = kClassSizes[sc];
    hdr->remoteFree.store(nullptr, std::memory_order_relaxed);
    hdr->ownerTid = tid;
    hdr->sizeClass = static_cast<std::uint16_t>(sc);
    hdr->blockSize = bs;
    hdr->nextOwned = tHeap.ownedPages[sc];
    tHeap.ownedPages[sc] = hdr;

    const std::size_t count = (kPageSize - sizeof(PageHeader)) / bs;
    std::uint8_t* first = base + sizeof(PageHeader);
    for (std::size_t i = 1; i + 1 < count; ++i) {
        *reinterpret_cast<void**>(first + i * bs) = first + (i + 1) * bs;
    }
    *reinterpret_cast<void**>(first + (count - 1) * bs) = tHeap.freeHead[sc];
    tHeap.freeHead[sc] = first + bs;
    return first;
}

inline void* FastAlloc(std::size_t size, std::size_t align) noexcept {
    if (!g_arenaReady.load(std::memory_order_acquire) || tHeap.inNewlib != 0) return nullptr;
    if (size > 4096 || align > 64 || (align != 0 && (align & (align - 1)) != 0)) return nullptr;
    const int sc = PickSizeClass(size, align);
    if (sc < 0) return nullptr;
    if (void* blk = tHeap.freeHead[sc]) {
        tHeap.freeHead[sc] = *reinterpret_cast<void**>(blk);
        return blk;
    }
    return RefillClass(sc);
}

inline bool FastFree(void* ptr) noexcept {
    if (!ptr) return true;
    if (!InArena(ptr)) return false;
    PageHeader* page = PageFor(ptr);
    const std::uint32_t tid = tHeap.tid;
    if (tid != 0 && page->ownerTid == tid) {
        const std::uint16_t sc = page->sizeClass;
        *reinterpret_cast<void**>(ptr) = tHeap.freeHead[sc];
        tHeap.freeHead[sc] = ptr;
        return true;
    }
    void* head = page->remoteFree.load(std::memory_order_relaxed);
    do {
        *reinterpret_cast<void**>(ptr) = head;
    } while (!page->remoteFree.compare_exchange_weak(
        head, ptr, std::memory_order_release, std::memory_order_relaxed));
    return true;
}

} // namespace

extern "C" void charged_switch_init_fast_alloc(void) {
    if (g_arenaReady.load(std::memory_order_acquire)) return;
    void* mem = __real__memalign_r(_REENT, kPageSize, kArenaSize);
    if (!mem) return;
    g_arenaBase = reinterpret_cast<std::uintptr_t>(mem);
    g_arenaReady.store(true, std::memory_order_release);
}

extern "C" {

void* __wrap__malloc_r(struct _reent* r, std::size_t size) {
    if (void* p = FastAlloc(size, 16)) return p;
    return __real__malloc_r(r, size);
}

void __wrap__free_r(struct _reent* r, void* ptr) {
    if (FastFree(ptr)) return;
    __real__free_r(r, ptr);
}

void* __wrap__memalign_r(struct _reent* r, std::size_t align, std::size_t size) {
    if (void* p = FastAlloc(size, align)) return p;
    const NewlibHeapOnly newlib;
    return __real__memalign_r(r, align, size);
}

void* __wrap__calloc_r(struct _reent* r, std::size_t n, std::size_t elemSize) {
    if (n != 0 && elemSize > (std::size_t(-1) / n)) return __real__calloc_r(r, n, elemSize);
    const std::size_t total = n * elemSize;
    if (void* p = FastAlloc(total, 16)) {
        if (total > 0) std::memset(p, 0, total);
        return p;
    }
    const NewlibHeapOnly newlib;
    return __real__calloc_r(r, n, elemSize);
}

void* __wrap__realloc_r(struct _reent* r, void* ptr, std::size_t size) {
    if (!ptr) return __wrap__malloc_r(r, size);
    if (size == 0) {
        __wrap__free_r(r, ptr);
        return nullptr;
    }
    if (InArena(ptr)) {
        const PageHeader* page = PageFor(ptr);
        const std::size_t oldSize = page->blockSize;
        if (size <= oldSize) return ptr;
        void* next = __wrap__malloc_r(r, size);
        if (!next) return nullptr;
        std::memcpy(next, ptr, oldSize);
        FastFree(ptr);
        return next;
    }
    return __real__realloc_r(r, ptr, size);
}

std::size_t __wrap__malloc_usable_size_r(struct _reent* r, void* ptr) {
    if (ptr && InArena(ptr)) return PageFor(ptr)->blockSize;
    return __real__malloc_usable_size_r(r, ptr);
}

} // extern "C"
