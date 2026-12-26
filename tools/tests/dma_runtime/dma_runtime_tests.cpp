#include <Windows.h>
using NTSTATUS = LONG;
#include "DMALibrary/libs/vmmdll.h"
#include "DMALibrary/Memory/ScatterReadTracker.h"
#include "DMALibrary/Memory/ScatterCoalescer.h"

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    struct Fixture {
        std::filesystem::path path;
        VMM_HANDLE vmm = nullptr;
        VMMDLL_SCATTER_HANDLE scatter = nullptr;
        HANDLE leech = nullptr;
        PPMEM_SCATTER pages = nullptr;
        ~Fixture()
        {
            if (scatter) VMMDLL_Scatter_CloseHandle(scatter);
            if (vmm) VMMDLL_Close(vmm);
            if (pages) LcMemFree(pages);
            if (leech) LcClose(leech);
            std::error_code error;
            if (!path.empty()) std::filesystem::remove(path, error);
        }
    };
}

int main()
{
    try {
        Fixture fixture;
        std::array<wchar_t, MAX_PATH> tempPath{}, tempName{};
        const DWORD tempLength = GetTempPathW(static_cast<DWORD>(tempPath.size()), tempPath.data());
        Require(tempLength > 0 && tempLength < tempPath.size(), "temporary path");
        Require(GetTempFileNameW(tempPath.data(), L"dma", 0, tempName.data()) != 0, "temporary fixture");
        fixture.path = tempName.data();
        std::array<BYTE, 8192> data{};
        data.fill(0x5a);
        const DWORD health = 100, deadHealth = 0;
        constexpr QWORD fixtureSize = 16 * 1024 * 1024; // upstream file backend minimum
        std::memcpy(data.data() + 256, &health, sizeof(health));
        std::memcpy(data.data() + 512, &deadHealth, sizeof(deadHealth));
        {
            std::ofstream output(fixture.path, std::ios::binary | std::ios::trunc);
            output.write(reinterpret_cast<const char*>(data.data()), data.size());
            output.seekp(fixtureSize - 1);
            output.put('\0');
            Require(output.good(), "write own synthetic fixture");
        }
        const std::string devicePath = fixture.path.string();
        // Pinned upstream test-only option: no OS parsing, process access,
        // symbols, Python or hardware. The device is our own local test file.
        LPCSTR arguments[] = {"", "-printf", "-device", devicePath.c_str(),
            "-_internal_physical_memory_only", "-disable-python", "-disable-symbols",
            "-disable-symbolserver", "-norefresh"};
        fixture.vmm = VMMDLL_Initialize(static_cast<DWORD>(std::size(arguments)), arguments);
        Require(fixture.vmm != nullptr, "initialize physical file backend");
        ULONG64 version = 0;
        Require(VMMDLL_ConfigGet(fixture.vmm, VMMDLL_OPT_CONFIG_VMM_VERSION_MINOR, &version) &&
            version == 19, "loaded MemProcFS minor version");
        Require(VMMDLL_ConfigGet(fixture.vmm, VMMDLL_OPT_CONFIG_VMM_VERSION_REVISION, &version) &&
            version == 0, "loaded MemProcFS revision");

        const DWORD physicalPid = static_cast<DWORD>(-1);
        fixture.scatter = VMMDLL_Scatter_Initialize(fixture.vmm, physicalPid, VMMDLL_FLAG_NOCACHE);
        Require(fixture.scatter != nullptr, "scatter handle");
        dma::ScatterReadTracker<DWORD> tracker;
        for (int cycle = 0; cycle < 256; ++cycle) {
            DWORD live = 99, dead = 99, missing = 99;
            DWORD liveBytes = 0, deadBytes = 0, missingBytes = 0, crossingBytes = 0;
            std::array<BYTE, 32> crossing{};
            auto queue = [&](QWORD address, void* buffer, DWORD size, DWORD* bytes) {
                auto* request = tracker.Add(size, bytes);
                Require(request != nullptr, "stable completion storage");
                request->prepared = VMMDLL_Scatter_PrepareEx(fixture.scatter, address, size,
                    static_cast<PBYTE>(buffer), &request->completed) != FALSE;
                Require(request->prepared, "prepare synthetic range");
            };
            queue(256, &live, sizeof(live), &liveBytes);
            queue(512, &dead, sizeof(dead), &deadBytes);
            queue(fixtureSize, &missing, sizeof(missing), &missingBytes);
            queue(fixtureSize - 16, crossing.data(), static_cast<DWORD>(crossing.size()), &crossingBytes);
            Require(live == 0 && dead == 0 && missing == 0, "PrepareEx zero-fill contract");
            const bool dispatched = VMMDLL_Scatter_ExecuteRead(fixture.scatter) != FALSE;
            const auto quality = tracker.Complete(dispatched);
            Require(dispatched, "partial batch still dispatches successfully");
            Require(live == 100 && liveBytes == 4, "valid nonzero read");
            Require(dead == 0 && deadBytes == 4, "valid zero is different from read failure");
            Require(missing == 0 && missingBytes == 0, "out-of-range is not a complete zero");
            Require(crossingBytes == 16, "partial range byte count");
            Require(quality.requests == 4 && quality.requestedBytes == 44 &&
                quality.completedBytes == 24 && quality.incompleteRequests == 2, "exact batch quality");
            Require(VMMDLL_Scatter_Clear(fixture.scatter, physicalPid, VMMDLL_FLAG_NOCACHE) != FALSE, "clear batch");
            tracker.Reset();
        }

        // Verify ScatterCoalescer against real MemProcFS: same-page merging,
        // deduplication, cross-page safety (valid page next to unmapped page),
        // partial-page byte count, and live benchmark vs uncoalesced scatter.
        {
            dma::ScatterCoalescer<DWORD> coalescer;
            DWORD v1 = 99, v2 = 99, vDup = 99, vMiss = 99;
            DWORD b1 = 0, b2 = 0, bDup = 0, bMiss = 0, bCross = 0;
            std::array<BYTE, 32> crossing{};
            Require(coalescer.Add(256, &v1, sizeof(v1), &b1), "coalesce add v1");
            Require(coalescer.Add(256, &vDup, sizeof(vDup), &bDup), "coalesce add dup");
            Require(coalescer.Add(512, &v2, sizeof(v2), &b2), "coalesce add v2 same page");
            Require(coalescer.Add(fixtureSize, &vMiss, sizeof(vMiss), &bMiss), "coalesce add unmapped");
            Require(coalescer.Add(fixtureSize - 16, crossing.data(), static_cast<DWORD>(crossing.size()), &bCross), "coalesce add crossing");
            Require(v1 == 0 && vDup == 0 && v2 == 0 && vMiss == 0, "coalescer zero-fill contract");
            const uint32_t prepFails = coalescer.PrepareRanges(
                [&](uint64_t addr, uint8_t* dst, DWORD sz, DWORD* done) noexcept {
                    return VMMDLL_Scatter_PrepareEx(fixture.scatter, addr, sz, static_cast<PBYTE>(dst), done) != FALSE;
                });
            Require(prepFails == 0, "coalesced prepare");
            const bool dispatched = VMMDLL_Scatter_ExecuteRead(fixture.scatter) != FALSE;
            const auto stats = coalescer.Complete(dispatched);
            Require(dispatched, "coalesced execute");
            Require(v1 == 100 && b1 == 4 && vDup == 100 && bDup == 4, "coalesced duplicate values");
            Require(v2 == 0 && b2 == 4, "coalesced valid zero");
            Require(vMiss == 0 && bMiss == 0, "coalesced unmapped fails cleanly");
            Require(bCross == 16, "coalesced cross-boundary partial bytes");
            // 5 logical reads (256, 256, 512 on page 0 -> 1 range; crossing -> 1 range; fixtureSize -> 1 range) = 3 physical ranges, 2 merged!
            Require(stats.physicalRanges == 3 && stats.coalescedMerges == 2, "coalesced range reduction");
            Require(stats.quality.requests == 5 && stats.quality.incompleteRequests == 2, "coalesced batch quality");
            Require(VMMDLL_Scatter_Clear(fixture.scatter, physicalPid, VMMDLL_FLAG_NOCACHE) != FALSE, "clear coalesced");
            coalescer.Reset();

            // Live MemProcFS benchmark: 500 cycles x 120 realistic entity fields (12 fields/entity x 10 entities on same pages).
            constexpr int kEntities = 10;
            constexpr int kFieldsPerEntity = 12;
            constexpr int kBenchCycles = 500;
            constexpr QWORD kFieldOffsets[kFieldsPerEntity] = {
                0x40, 0x44, 0x48, 0x60, 0x80, 0x98, 0xC0, 0x110, 0x138, 0x180, 0x190, 0x1C0
            };
            std::array<std::array<DWORD, kFieldsPerEntity>, kEntities> outVals{};
            std::array<std::array<DWORD, kFieldsPerEntity>, kEntities> outBytes{};

            const auto tRaw0 = std::chrono::steady_clock::now();
            for (int c = 0; c < kBenchCycles; ++c) {
                for (int e = 0; e < kEntities; ++e) {
                    const QWORD base = 0x10000ULL + static_cast<QWORD>(e) * 0x1000ULL;
                    for (int f = 0; f < kFieldsPerEntity; ++f) {
                        auto* r = tracker.Add(sizeof(DWORD), &outBytes[e][f]);
                        r->prepared = VMMDLL_Scatter_PrepareEx(fixture.scatter, base + kFieldOffsets[f],
                            sizeof(DWORD), reinterpret_cast<PBYTE>(&outVals[e][f]), &r->completed) != FALSE;
                    }
                }
                const bool ok = VMMDLL_Scatter_ExecuteRead(fixture.scatter) != FALSE;
                (void)tracker.Complete(ok);
                (void)VMMDLL_Scatter_Clear(fixture.scatter, physicalPid, VMMDLL_FLAG_NOCACHE);
                tracker.Reset();
            }
            const auto tRaw1 = std::chrono::steady_clock::now();

            uint64_t totalPhysRanges = 0, totalLogical = 0;
            for (int c = 0; c < kBenchCycles; ++c) {
                for (int e = 0; e < kEntities; ++e) {
                    const QWORD base = 0x10000ULL + static_cast<QWORD>(e) * 0x1000ULL;
                    for (int f = 0; f < kFieldsPerEntity; ++f) {
                        (void)coalescer.Add(base + kFieldOffsets[f], &outVals[e][f], sizeof(DWORD), &outBytes[e][f]);
                    }
                }
                (void)coalescer.PrepareRanges([&](uint64_t addr, uint8_t* dst, DWORD sz, DWORD* done) noexcept {
                    return VMMDLL_Scatter_PrepareEx(fixture.scatter, addr, sz, static_cast<PBYTE>(dst), done) != FALSE;
                });
                const bool ok = VMMDLL_Scatter_ExecuteRead(fixture.scatter) != FALSE;
                const auto st = coalescer.Complete(ok);
                totalPhysRanges += st.physicalRanges;
                totalLogical += st.quality.requests;
                (void)VMMDLL_Scatter_Clear(fixture.scatter, physicalPid, VMMDLL_FLAG_NOCACHE);
                coalescer.Reset();
            }
            const auto tCoal1 = std::chrono::steady_clock::now();

            VMMDLL_SCATTER_HANDLE cachedScatter = VMMDLL_Scatter_Initialize(fixture.vmm, physicalPid, 0);
            Require(cachedScatter != nullptr, "cached scatter handle");
            const auto tCache0 = std::chrono::steady_clock::now();
            for (int c = 0; c < kBenchCycles; ++c) {
                for (int e = 0; e < kEntities; ++e) {
                    const QWORD base = 0x10000ULL + static_cast<QWORD>(e) * 0x1000ULL;
                    for (int f = 0; f < kFieldsPerEntity; ++f) {
                        (void)coalescer.Add(base + kFieldOffsets[f], &outVals[e][f], sizeof(DWORD), &outBytes[e][f]);
                    }
                }
                (void)coalescer.PrepareRanges([&](uint64_t addr, uint8_t* dst, DWORD sz, DWORD* done) noexcept {
                    return VMMDLL_Scatter_PrepareEx(cachedScatter, addr, sz, static_cast<PBYTE>(dst), done) != FALSE;
                });
                const bool ok = VMMDLL_Scatter_ExecuteRead(cachedScatter) != FALSE;
                (void)coalescer.Complete(ok);
                (void)VMMDLL_Scatter_Clear(cachedScatter, physicalPid, 0);
                coalescer.Reset();
            }
            const auto tCache1 = std::chrono::steady_clock::now();
            VMMDLL_Scatter_CloseHandle(cachedScatter);

            const auto rawUs = std::chrono::duration_cast<std::chrono::microseconds>(tRaw1 - tRaw0).count();
            const auto coalUs = std::chrono::duration_cast<std::chrono::microseconds>(tCoal1 - tRaw1).count();
            const auto cacheUs = std::chrono::duration_cast<std::chrono::microseconds>(tCache1 - tCache0).count();
            Require(totalPhysRanges == static_cast<uint64_t>(kBenchCycles * kEntities), "12 fields/entity coalesced to 1 range/entity");
            std::cout << "[BENCH] Real MemProcFS 500x120 reads: raw_nocache=" << rawUs
                      << " us (" << totalLogical << " ranges) vs coalesced_nocache=" << coalUs
                      << " us (" << totalPhysRanges << " ranges) vs coalesced_cached=" << cacheUs << " us\n";
        }
        VMMDLL_Scatter_CloseHandle(fixture.scatter);
        fixture.scatter = nullptr;
        VMMDLL_Close(fixture.vmm);
        fixture.vmm = nullptr;

        LC_CONFIG config{};
        config.dwVersion = LC_CONFIG_VERSION;
        Require(devicePath.size() < sizeof(config.szDevice), "device path length");
        strcpy_s(config.szDevice, devicePath.c_str());
        fixture.leech = LcCreate(&config);
        Require(fixture.leech != nullptr, "LeechCore LC_CONFIG ABI");
        Require(LcAllocScatter1(2, &fixture.pages) != FALSE, "LeechCore scatter allocation");
        fixture.pages[0]->qwA = 0;
        fixture.pages[1]->qwA = fixtureSize;
        LC_READ_PAGE_RESULT results[2]{};
        Require(LcReadScatterEx(fixture.leech, 2, fixture.pages, results) != FALSE, "new typed scatter API export");
        Require(fixture.pages[0]->f && results[0] == LC_READ_PAGE_RESULT_SUCCESS, "typed valid page");
        Require(!fixture.pages[1]->f && results[1] != LC_READ_PAGE_RESULT_SUCCESS &&
            results[1] != LC_READ_PAGE_RESULT_SUCCESS_AFTER_RETRY, "typed failed page");
        std::cout << "dma_runtime_tests passed: real pinned DLLs, file backend, 256 mixed batches; no FPGA/process access.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "dma_runtime_tests failed: " << error.what() << '\n';
        return 1;
    }
}
