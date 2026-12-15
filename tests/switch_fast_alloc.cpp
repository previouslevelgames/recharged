// The Switch's pool for small blocks (src/platform/switch/nx_fast_alloc.cpp) in
// front of a model of newlib's heap. As in newlib, the model's memalign and
// calloc get their block from the wrapped malloc and then use the chunk header
// in front of it, which only newlib's own blocks have.
#include <reent.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

struct _reent g_reent;

extern "C"
{
void charged_switch_init_fast_alloc(void);
void* __wrap__malloc_r(struct _reent* r, std::size_t size);
void __wrap__free_r(struct _reent* r, void* ptr);
void* __wrap__memalign_r(struct _reent* r, std::size_t align, std::size_t size);
void* __wrap__calloc_r(struct _reent* r, std::size_t n, std::size_t elemSize);
void* __wrap__realloc_r(struct _reent* r, void* ptr, std::size_t size);
std::size_t __wrap__malloc_usable_size_r(struct _reent* r, void* ptr);
}

namespace
{
int failures = 0;

void Check(bool passed, const char* message)
{
    if (!passed && ++failures <= 20)
        std::cerr << message << '\n';
}

// The model's blocks: address -> the host's block and the size asked for.
struct NewlibBlock
{
    void* host;
    std::size_t size;
};
std::mutex blocksMutex;
std::map<void*, NewlibBlock> blocks;

void* NewlibAllocate(std::size_t align, std::size_t size)
{
    align = std::max<std::size_t>(align, 16);
    void* host = std::malloc(size + align);
    if (!host)
        return nullptr;
    void* block = reinterpret_cast<void*>((reinterpret_cast<std::uintptr_t>(host) + align - 1) & ~(align - 1));
    const std::lock_guard<std::mutex> lock(blocksMutex);
    blocks[block] = {host, size};
    return block;
}

bool NewlibOwns(void* block)
{
    const std::lock_guard<std::mutex> lock(blocksMutex);
    return blocks.count(block) != 0;
}
} // namespace

extern "C"
{
void* __real__malloc_r(struct _reent*, std::size_t size)
{
    return NewlibAllocate(16, size);
}

void __real__free_r(struct _reent*, void* ptr)
{
    if (!ptr)
        return;
    const std::lock_guard<std::mutex> lock(blocksMutex);
    const auto found = blocks.find(ptr);
    Check(found != blocks.end(), "newlib was asked to free a block it never gave out");
    if (found == blocks.end())
        return;
    std::free(found->second.host);
    blocks.erase(found);
}

void* __real__memalign_r(struct _reent* r, std::size_t align, std::size_t size)
{
    if (align <= 16)
        return __wrap__malloc_r(r, size);
    align = std::max<std::size_t>(align, 32);
    const std::size_t chunk = size + 23 > 46 ? (size + 23) & ~std::size_t(15) : 32;
    void* block = __wrap__malloc_r(r, chunk + align + 32);
    Check(!block || NewlibOwns(block), "newlib's memalign was given a pool block");
    __wrap__free_r(r, block);
    return NewlibAllocate(align, size);
}

void* __real__calloc_r(struct _reent* r, std::size_t n, std::size_t elemSize)
{
    if (n != 0 && elemSize > SIZE_MAX / n)
        return nullptr;
    void* block = __wrap__malloc_r(r, n * elemSize);
    Check(!block || NewlibOwns(block), "newlib's calloc was given a pool block");
    if (block)
        std::memset(block, 0, n * elemSize);
    return block;
}

void* __real__realloc_r(struct _reent* r, void* ptr, std::size_t size)
{
    std::size_t old = 0;
    {
        const std::lock_guard<std::mutex> lock(blocksMutex);
        old = blocks.at(ptr).size;
    }
    void* next = __wrap__malloc_r(r, size);
    if (!next)
        return nullptr;
    std::memcpy(next, ptr, std::min(old, size));
    __wrap__free_r(r, ptr);
    return next;
}

std::size_t __real__malloc_usable_size_r(struct _reent*, void* ptr)
{
    const std::lock_guard<std::mutex> lock(blocksMutex);
    return blocks.at(ptr).size;
}
}

namespace
{
struct Block
{
    std::uint8_t* data;
    std::size_t size;
    std::uint8_t fill;
};

// The program's malloc: devkitA64 aligns every block of 32 bytes and more to 32.
void* Malloc(std::size_t size)
{
    return size >= 32 ? __wrap__memalign_r(_REENT, 32, size) : __wrap__malloc_r(_REENT, size);
}

class Program
{
public:
    explicit Program(unsigned seed)
        : random(seed)
    {
    }

    void Take(std::uint8_t* data, std::size_t size, std::size_t align, bool zeroed)
    {
        Check(data != nullptr, "an allocation failed");
        if (!data)
            return;
        Check(reinterpret_cast<std::uintptr_t>(data) % align == 0, "a block has the wrong alignment");
        Check(__wrap__malloc_usable_size_r(_REENT, data) >= size, "a block is too small");
        if (zeroed)
            Check(std::all_of(data, data + size, [](std::uint8_t byte) { return byte == 0; }),
                "a calloc block is not empty");
        const auto fill = static_cast<std::uint8_t>(random() | 1u);
        std::memset(data, fill, size);
        held.push_back({data, size, fill});
    }

    void Allocate(std::size_t size)
    {
        switch (random() % 8)
        {
        case 0:
            Take(static_cast<std::uint8_t*>(__wrap__calloc_r(_REENT, 1, size)), size, 16, true);
            break;
        case 1:
        {
            const std::size_t align = std::size_t(32) << (random() % 5);
            Take(static_cast<std::uint8_t*>(__wrap__memalign_r(_REENT, align, size)), size, align, false);
            break;
        }
        default:
            Take(static_cast<std::uint8_t*>(Malloc(size)), size, size >= 32 ? 32 : 16, false);
        }
    }

    void Verify(const Block& block)
    {
        Check(std::all_of(block.data, block.data + block.size, [&](std::uint8_t byte) { return byte == block.fill; }),
            "a block was overwritten");
    }

    void Free(std::size_t index)
    {
        std::swap(held[index], held.back());
        Verify(held.back());
        __wrap__free_r(_REENT, held.back().data);
        held.pop_back();
    }

    void Grow(std::size_t index)
    {
        Block& block = held[index];
        Verify(block);
        const std::size_t size = block.size + 1 + random() % 600;
        auto* next = static_cast<std::uint8_t*>(__wrap__realloc_r(_REENT, block.data, size));
        Check(next != nullptr, "an allocation failed");
        if (!next)
            return;
        Verify({next, block.size, block.fill});
        std::memset(next, block.fill, size);
        block.data = next;
        block.size = size;
    }

    void Steps(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const unsigned what = random() % 16;
            if (what < 8 || held.empty())
                Allocate(1 + random() % (random() % 4 ? 300 : 5000));
            else if (what < 10)
                Grow(random() % held.size());
            else
                Free(random() % held.size());
        }
    }

    void FreeAll()
    {
        while (!held.empty())
            Free(held.size() - 1);
    }

private:
    std::mt19937 random;
    std::vector<Block> held;
};
} // namespace

int main()
{
    charged_switch_init_fast_alloc();

    // Room in the pool: small blocks come from it, whatever was asked before.
    void* aligned = __wrap__memalign_r(_REENT, 256, 100);
    Check(NewlibOwns(aligned) && reinterpret_cast<std::uintptr_t>(aligned) % 256 == 0,
        "a large alignment comes from newlib's heap");
    void* small = Malloc(100);
    Check(!NewlibOwns(small), "a small block comes from the pool");
    void* large = Malloc(5000);
    Check(NewlibOwns(large), "a large block comes from newlib's heap");
    Check(__wrap__calloc_r(_REENT, SIZE_MAX / 2, 4) == nullptr, "calloc refuses a size that overflows");
    void* after = Malloc(100);
    Check(!NewlibOwns(after), "small blocks still come from the pool afterwards");
    for (void* block : {aligned, small, large, after})
        __wrap__free_r(_REENT, block);
    Program program(1);
    program.Steps(20000);

    // This thread's largest blocks take all the pages that are left.
    std::vector<void*> filling;
    void* last = Malloc(4096);
    for (; !NewlibOwns(last); last = Malloc(4096))
        filling.push_back(last);
    __wrap__free_r(_REENT, last);
    Check(filling.size() > 10000, "the pool is as large as expected");

    // The full pool takes its blocks back from other threads, too.
    std::vector<void*> others;
    for (int i = 0; i < 200; ++i)
        others.push_back(Malloc(4096));
    Check(std::all_of(others.begin(), others.end(), NewlibOwns), "a full pool has no more blocks");
    std::thread([&] {
        for (int i = 0; i < 100; ++i)
        {
            __wrap__free_r(_REENT, filling.back());
            filling.pop_back();
        }
    }).join();
    const auto taken = others.size();
    for (int i = 0; i < 200; ++i)
        others.push_back(Malloc(4096));
    Check(std::count_if(others.begin() + taken, others.end(), [](void* block) { return !NewlibOwns(block); }) == 100,
        "blocks another thread returned are used again");
    for (void* block : others)
        __wrap__free_r(_REENT, block);

    // A full pool: some sizes have free blocks, others come from newlib's heap.
    for (std::size_t i = 0; i < filling.size(); i += 2)
        __wrap__free_r(_REENT, filling[i]);
    program.Steps(200000);

    // New threads have no pages of their own any more.
    std::vector<std::thread> threads;
    for (unsigned seed = 2; seed < 6; ++seed)
        threads.emplace_back([seed] {
            Program other(seed);
            other.Steps(20000);
            other.FreeAll();
        });
    program.Steps(50000);
    for (std::thread& thread : threads)
        thread.join();

    program.FreeAll();
    for (std::size_t i = 1; i < filling.size(); i += 2)
        __wrap__free_r(_REENT, filling[i]);
    Check(blocks.size() == 1, "newlib's heap holds the pool alone at the end");

    if (failures)
        std::cerr << failures << " checks failed\n";
    return failures != 0;
}
