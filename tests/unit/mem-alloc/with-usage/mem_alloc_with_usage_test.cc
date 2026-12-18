/*
 * Copyright (C) 2026 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "test_helper.h"
#include "gtest/gtest.h"

#include "bh_platform.h"
#include "bh_read_file.h"
#include "wasm_export.h"
#include "wasm_memory.h"
#include "wasm_runtime.h"
#include "wasm_runtime_common.h"

#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

/* The runtime hands allocation sizes to the embedder allocator callbacks.
 * Linear memory byte sizes exceed 4 GiB on 64-bit targets (the largest
 * memory32 is 4 GiB, a memory64 can be larger), so the callbacks receive
 * the size as size_t.  This suite registers a size_t allocator and checks
 * what actually arrives, both for runtime allocations and for linear
 * memory obtained and grown through WASM_MEM_ALLOC_WITH_USAGE.
 */

#define FULL_MEMORY32_SIZE (4ull << 30)

namespace {

struct AllocEvent {
    mem_alloc_usage_t usage;
    size_t size;
};

std::vector<AllocEvent> g_events;
std::map<void *, size_t> g_blocks;

size_t
round_up_page(size_t size)
{
    const size_t page = (size_t)os_getpagesize();

    return (size + page - 1) & ~(page - 1);
}

void *
map_block(size_t size)
{
    /* An anonymous private mapping is zero filled, so the allocator
     * contract for Alloc_For_LinearMemory is met without touching the
     * pages.  MAP_NORESERVE keeps the 4 GiB mappings affordable. */
    void *addr =
        mmap(nullptr, size, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);

    if (addr == MAP_FAILED) {
        return nullptr;
    }
    g_blocks[addr] = size;
    return addr;
}

void
unmap_block(void *ptr)
{
    std::map<void *, size_t>::iterator it = g_blocks.find(ptr);

    if (it != g_blocks.end()) {
        munmap(ptr, it->second);
        g_blocks.erase(it);
    }
}

size_t
tracked_size(void *ptr)
{
    std::map<void *, size_t>::iterator it = g_blocks.find(ptr);

    return it == g_blocks.end() ? 0 : it->second;
}

} // namespace

/* Embedder allocator callbacks: the usage parameter that
 * WASM_MEM_ALLOC_WITH_USAGE adds, and size_t sizes. */
void *
arena_malloc(mem_alloc_usage_t usage, size_t size)
{
    g_events.push_back(AllocEvent{ usage, size });

    return map_block(size ? round_up_page(size) : 8);
}

void *
arena_realloc(mem_alloc_usage_t usage, bool full_size_mmaped, void *ptr,
              size_t size)
{
    g_events.push_back(AllocEvent{ usage, size });

    size_t old_size = tracked_size(ptr);
    void *new_block = map_block(size ? round_up_page(size) : 8);

    if (!new_block) {
        return nullptr; /* the old block stays valid */
    }
    if (ptr) {
        memcpy(new_block, ptr, std::min(old_size, size));
        unmap_block(ptr);
    }
    return new_block;
}

void
arena_free(mem_alloc_usage_t usage, void *ptr)
{
    unmap_block(ptr);
}

class mem_alloc_with_usage_test : public testing::Test
{
  protected:
    void SetUp() override
    {
        RuntimeInitArgs init_args;

        memset(&init_args, 0, sizeof(init_args));

        init_args.mem_alloc_type = Alloc_With_Allocator;
        init_args.mem_alloc_option.allocator.malloc_func =
            (void *)arena_malloc;
        init_args.mem_alloc_option.allocator.realloc_func =
            (void *)arena_realloc;
        init_args.mem_alloc_option.allocator.free_func = (void *)arena_free;

        ASSERT_TRUE(wasm_runtime_full_init(&init_args));
    }

    void TearDown() override
    {
        if (inst_) {
            wasm_runtime_deinstantiate(inst_);
        }
        if (module_) {
            wasm_runtime_unload(module_);
        }
        if (buf_) {
            wasm_runtime_free(buf_);
        }
        for (std::map<void *, size_t>::iterator it = g_blocks.begin();
             it != g_blocks.end(); ++it) {
            munmap(it->first, it->second);
        }
        g_blocks.clear();
        g_events.clear();
        wasm_runtime_destroy();
    }

    /* Load a fixture compiled into the test binary's directory. */
    void
    load(const char *fixture)
    {
        std::string path = get_test_binary_dir() + "/" + fixture;
        char error_buf[128] = { 0 };

        buf_ = (uint8 *)bh_read_file_to_buffer(path.c_str(), &buf_size_);
        ASSERT_NE(nullptr, buf_);
        module_ =
            wasm_runtime_load(buf_, buf_size_, error_buf, sizeof(error_buf));
        ASSERT_NE(nullptr, module_) << error_buf;
    }

    void
    instantiate()
    {
        char error_buf[128] = { 0 };

        inst_ = wasm_runtime_instantiate(module_, 16 * 1024, 0, error_buf,
                                         sizeof(error_buf));
        ASSERT_NE(nullptr, inst_) << error_buf;
    }

    WASMMemoryInstance *
    memory()
    {
        return wasm_get_default_memory((WASMModuleInstance *)inst_);
    }

    /* The size the allocator received for the first Alloc_For_LinearMemory
     * allocation, 0 when there was none. */
    size_t
    first_linear_memory_size() const
    {
        for (size_t i = 0; i < g_events.size(); i++) {
            if (g_events[i].usage == Alloc_For_LinearMemory) {
                return g_events[i].size;
            }
        }
        return 0;
    }

    /* The size the allocator received for the last Alloc_For_LinearMemory
     * allocation, 0 when there was none. */
    size_t
    last_linear_memory_size() const
    {
        for (size_t i = g_events.size(); i > 0; i--) {
            if (g_events[i - 1].usage == Alloc_For_LinearMemory) {
                return g_events[i - 1].size;
            }
        }
        return 0;
    }

    uint32 buf_size_ = 0;
    uint8 *buf_ = nullptr;
    wasm_module_t module_ = nullptr;
    wasm_module_inst_t inst_ = nullptr;
};

TEST_F(mem_alloc_with_usage_test, runtime_alloc_reports_size_t)
{
    void *p = wasm_runtime_malloc(64);

    ASSERT_NE(nullptr, p);
    ASSERT_FALSE(g_events.empty());
    EXPECT_EQ(Alloc_For_Runtime, g_events.back().usage);
    EXPECT_EQ(64u, g_events.back().size);

    memset(p, 0x5a, 64);
    wasm_runtime_free(p);
}

TEST_F(mem_alloc_with_usage_test, linear_memory_larger_than_4g_reaches_allocator)
{
    load("mem_full.wasm");
    instantiate();

    /* The largest memory32 asks the allocator for exactly 4 GiB; a size
     * truncated to 32 bits arrives as 0. */
    ASSERT_EQ(FULL_MEMORY32_SIZE, first_linear_memory_size());

    WASMMemoryInstance *m = memory();
    ASSERT_NE(nullptr, m);
    ASSERT_EQ(FULL_MEMORY32_SIZE, m->memory_data_size);

    /* the mapping really is 4 GiB large: the last byte is inside it */
    m->memory_data[FULL_MEMORY32_SIZE - 1] = 0x5a;
    EXPECT_EQ(0x5a, m->memory_data[FULL_MEMORY32_SIZE - 1]);
}

TEST_F(mem_alloc_with_usage_test, growing_to_4g_reaches_allocator)
{
    load("mem_grow.wasm");
    instantiate();

    /* one page for the initial memory */
    ASSERT_EQ(64 * 1024ull, first_linear_memory_size());

    WASMMemoryInstance *m = memory();
    ASSERT_NE(nullptr, m);
    m->memory_data[5] = 0x42;

    ASSERT_TRUE(wasm_runtime_enlarge_memory(inst_, 65535));

    /* Growing to the largest memory32 asks realloc_func for exactly 4 GiB;
     * a size truncated to 32 bits arrives as 0. */
    ASSERT_EQ(FULL_MEMORY32_SIZE, last_linear_memory_size());

    EXPECT_EQ(65536u, wasm_memory_get_cur_page_count(m));
    ASSERT_EQ(FULL_MEMORY32_SIZE, m->memory_data_size);
    /* the content survived the relocation */
    EXPECT_EQ(0x42, m->memory_data[5]);
    /* and the last byte is inside the new mapping */
    m->memory_data[FULL_MEMORY32_SIZE - 1] = 0xa5;
    EXPECT_EQ(0xa5, m->memory_data[FULL_MEMORY32_SIZE - 1]);
}
