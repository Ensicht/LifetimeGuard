// 松散纹理清理引用配对：仅在已验证的 Close 调用点配临时引用，不缓存纹理对象。
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include "NativeImageSearch.h"

namespace dstorage_guard {

// This is one verified game's ownership path, not a global COM refcount fix.
struct CleanupBlock {
    std::uintptr_t rva;
    const char *hex;
};
inline constexpr CleanupBlock cleanup_blocks[] = {
    {0xCF03328, "4885c07442488d0d5c11a607ff1536da7101488b064885c0741a488b0d2f11a607488b5108807a1900"
                "4889ce7420807e19007438488d0d2d11a6074883c4205e48ff25f9db7101904883c4205ec3"},
    {0xCF03376, "4889ce4c8d421048394220480f43f24c0f43c2498b10807a190074e7ebc2483b462072c24839ce74bd"
                "488b4e28488b01ff5018488b4e28488b01ff5010488d0dbe10a6074889f2e8ce010000eb98"},
    {0xCF03590, "e9bb3e6e12"},
    {0x1F5E7456, "488b421080781900750e4889c6488b008078190074f4eb164889d0488b7008807e19007509483b461"
                 "04889f074ede8a7c07fed4889c7488b48284885c9740e48c7472800000000488b01ff50104889f9e8"
                 "859ea1e04889f04883c4285f5ec3"},
    {0x5178DF, "48890e488d0d8fcb4414488d7c24304889fa4989f0e8379e170b488b3f488b4f28488b7424284839f17"
               "4264885f6740d488b064889f1ff5008488b4f28488977284885c97406488b01ff5010488b4c24284885"
               "c9740f48c744242800000000488b01ff501040b701e96affffff"},
};
inline constexpr std::uintptr_t cleanup_close_return_rva = 0xCF033A9;
inline constexpr std::uint32_t cleanup_game_timestamp = 0x6A7D2E58;
inline constexpr std::uint32_t cleanup_game_size = 0x2079C000;

// 1.42.0.3 retains the same cache ownership; its eraser has one extra dead-register read.
inline constexpr CleanupBlock cleanup_blocks_1_42_0_3[] = {
    {0xCF03AD8, "4885c07442488d0dcc19a807ff15d6e47301488b064885c0741a488b0d9f19a807488b5108807a1900"
                "4889ce7420807e19007438488d0d9d19a8074883c4205e48ff2599e67301904883c4205ec3"},
    {0xCF03B26, "4889ce4c8d421048394220480f43f24c0f43c2498b10807a190074e7ebc2483b462072c24839ce74bd"
                "488b4e28488b01ff5018488b4e28488b01ff5010488d0d2e19a8074889f2e8ce010000eb98"},
    {0xCF03D40, "e95b3f9912"},
    {0x1F897CA6, "488b421080781900750e4889c6488b008078190074f4eb164889d0488b7008807e19007509483b461"
                 "04889f074ede827c854ed66230de44b96004889c7488b48284885c9740e48c7472800000000488b01"
                 "ff50104889f9e82e9676e04889f04883c4285f5ec3"},
    {0x51760F, "48890e488d0d7fde4614488d7c24304889fa4989f0e807b0170b488b3f488b4f28488b7424284839f17"
               "4264885f6740d488b064889f1ff5008488b4f28488977284885c97406488b01ff5010488b4c24284885"
               "c9740f48c744242800000000488b01ff501040b701e96affffff"},
};

struct CleanupGameProfile {
    std::uintptr_t close_return_rva;
    const CleanupBlock *blocks;
    unsigned block_count;
};
inline constexpr CleanupGameProfile cleanup_game_profiles[] = {
    {cleanup_close_return_rva, cleanup_blocks, sizeof(cleanup_blocks) / sizeof(cleanup_blocks[0])},
    {0xCF03B59, cleanup_blocks_1_42_0_3,
     sizeof(cleanup_blocks_1_42_0_3) / sizeof(cleanup_blocks_1_42_0_3[0])},
};

inline unsigned cleanup_nibble(char c) {
    return c <= '9' ? c - '0' : c - 'a' + 10;
}
inline bool cleanup_read(const void *p, void *out, std::size_t size) {
    SIZE_T read{};
    return p && ReadProcessMemory(GetCurrentProcess(), p, out, size, &read) && read == size;
}

// Only RIP-relative operands move freely. Close, Release, tree-erase and the
// matching AddRef/Release on the insertion path all remain part of the proof.
inline std::uintptr_t discover_cleanup_caller(const void* base) {
    using Code = NativeCodePattern;
    const NativeImageSearch image(base);
    const Code before_close("4885c07442488d0d????????ff15????????488b064885c0741a488b0d????????488b510880"
                     "7a19004889ce7420807e19007438488d0d????????4883c4205e48ff25????????904883c420"
                     "5ec3");
    const Code close_release("4889ce4c8d421048394220480f43f24c0f43c2498b10807a190074e7ebc2483b462072c24839"
                     "ce74bd488b4e28488b01ff5018488b4e28488b01ff5010488d0d????????4889f2e8????????"
                     "eb98");
    const Code cache_insert("48890e488d0d????????488d7c24304889fa4989f0e8????????488b3f488b4f28488b742428"
                     "4839f174264885f6740d488b064889f1ff5008488b4f28488977284885c97406488b01ff5010"
                     "488b4c24284885c9740f48c744242800000000488b01ff501040b701e9????????");
    const Code erase_tree("56574883ec28488b421080781900750e4889c6488b008078190074f4eb164889d0"
                         "488b7008807e19007509483b46104889f074ede8????????");
    const Code release_node("4889c7488b48284885c9740e48c7472800000000488b01ff50104889f9e8????????"
                            "4889f04883c4285f5ec3");
    const Code dead_register_read("66230d????????");
    const Code unrelated_counter("488d0d????????668101????");
    const auto cleanup = image.unique(close_release,[&](auto at) {
        if (at <= before_close.size() || !image.matches(at-before_close.size(),before_close)) return false;
        const auto head=image.relative(at+64);
        if (!image.in_section(head,IMAGE_SCN_MEM_WRITE)) return false;
        const auto thunk=image.relative(at+72);
        if (!thunk || !image.matches(thunk,Code("e9????????"))) return false;
        const auto eraser=image.relative(thunk+1);
        if (!eraser || !image.matches(eraser,erase_tree) ||
            !image.in_section(image.relative(eraser+0x35),IMAGE_SCN_MEM_EXECUTE)) return false;
        auto tail=eraser+erase_tree.size();
        if (image.matches(tail,dead_register_read)) tail+=dead_register_read.size();
        else if (image.matches(tail,unrelated_counter)) {
            const auto counter=image.relative(tail+3);
            if (!image.in_section(counter,IMAGE_SCN_MEM_WRITE) || counter==head) return false;
            tail+=unrelated_counter.size();
        }
        if (!image.matches(tail,release_node) ||
            !image.in_section(image.relative(tail+30),IMAGE_SCN_MEM_EXECUTE)) return false;
        return image.unique(cache_insert,[&](auto insert) { return image.relative(insert+6)==head; })!=0;
    });
    return cleanup ? cleanup+51 : 0;
}

// Zero requires one complete ownership profile. 2 is unknown, 3 is ambiguous;
// 10..14 identify the first bad block of the closest nonmatching profile.
inline std::uint32_t validate_cleanup_image(const void *image,
                                            std::uintptr_t *close_return_rva = nullptr) {
    if (close_return_rva) {
        *close_return_rva = 0;
    }
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    const auto *base = static_cast<const std::uint8_t *>(image);
    if (!cleanup_read(base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew <= 0 || dos.e_lfanew > 0x10000 ||
        !cleanup_read(base + dos.e_lfanew, &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE ||
        nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return 1;
    }
    const CleanupGameProfile *profile{};
    unsigned best_matches{};
    std::uint32_t best_failure{2};
    for (const auto &candidate : cleanup_game_profiles) {
        unsigned matches{};
        std::uint32_t failure{};
        for (unsigned index = 0; index < candidate.block_count; ++index) {
            const auto &block = candidate.blocks[index];
            std::uint8_t bytes[256]{};
            const auto length = std::strlen(block.hex) / 2;
            bool matched = length <= sizeof(bytes) && block.rva < nt.OptionalHeader.SizeOfImage &&
                           length <= nt.OptionalHeader.SizeOfImage - block.rva &&
                           cleanup_read(base + block.rva, bytes, length);
            for (std::size_t i = 0; matched && i < length; ++i) {
                const auto expected =
                    (cleanup_nibble(block.hex[i * 2]) << 4U) | cleanup_nibble(block.hex[i * 2 + 1]);
                matched = bytes[i] == expected;
            }
            matches += matched;
            if (!matched && !failure) {
                failure = 10 + index;
            }
        }
        if (!failure && candidate.close_return_rva < nt.OptionalHeader.SizeOfImage) {
            if (profile) {
                return 3;
            }
            profile = &candidate;
        }
        if (matches > best_matches) {
            best_matches = matches;
            best_failure = failure ? failure : 2;
        }
    }
    const auto discovered = profile ? profile->close_return_rva : discover_cleanup_caller(image);
    if (!discovered) return best_failure;
    if (close_return_rva) *close_return_rva=discovered;
    return 0;
}

inline bool is_loose_texture_path(const wchar_t *path, std::size_t length) noexcept {
    if (!path || length < 6 || length > 32767) {
        return false;
    }
    // Check the final file extension only, never a directory containing '.tex.'.
    auto end = length;
    while (end && path[end - 1] >= L'0' && path[end - 1] <= L'9') {
        --end;
    }
    return end != length && end >= 5 && path[end - 5] == L'.' &&
           (path[end - 4] == L't' || path[end - 4] == L'T') &&
           (path[end - 3] == L'e' || path[end - 3] == L'E') &&
           (path[end - 2] == L'x' || path[end - 2] == L'X') && path[end - 1] == L'.';
}

class LooseTextureCleanup {
  public:
    // 核验原生引用归属；松散纹理是否进入这条路径由实际 Close 事件确认，不识别宿主构建。
    void initialize(const void *image) noexcept {
        std::uintptr_t close_return_rva{};
        const auto failure = validate_cleanup_image(image, &close_return_rva);
        failure_.store(failure, std::memory_order_relaxed);
        if (!failure) {
            caller_.store(reinterpret_cast<std::uintptr_t>(image) + close_return_rva,
                          std::memory_order_release);
        } else {
            caller_.store(0, std::memory_order_release);
        }
    }

    // 仅匹配原生清理调用点和纹理路径时配一次临时引用，由后续原生 Release 消耗。
    bool pair(void *wrapper, std::uintptr_t caller) noexcept {
        const auto expected = caller_.load(std::memory_order_acquire);
        if (!expected || caller != expected || !wrapper) {
            return false;
        }
        // The supported DirectStorage 1.2.3 wrapper is live at Close entry.
        // Its immutable std::wstring belongs to the internal file, not to a scene object.
        const auto *file = *reinterpret_cast<const std::uint8_t *const *>(
            static_cast<const std::uint8_t *>(wrapper) + 0x20);
        if (!file) {
            return false;
        }
        const auto length = *reinterpret_cast<const std::size_t *>(file + 0x20);
        const auto capacity = *reinterpret_cast<const std::size_t *>(file + 0x28);
        if (length > capacity || length > 32767) {
            return false;
        }
        const auto *path = capacity < 8 ? reinterpret_cast<const wchar_t *>(file + 0x10)
                                        : *reinterpret_cast<const wchar_t *const *>(file + 0x10);
        if (!is_loose_texture_path(path, length)) {
            return false;
        }
        using Ref = ULONG (*)(void *);
        const auto table = *reinterpret_cast<void ***>(wrapper);
        // The next native Release consumes this temporary reference. The map
        // eraser then consumes its own reference. Do not release it here again.
        reinterpret_cast<Ref>(table[1])(wrapper);
        paired_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    std::uintptr_t caller() const noexcept {
        return caller_.load(std::memory_order_acquire);
    }
    std::uint32_t failure() const noexcept {
        return failure_.load(std::memory_order_relaxed);
    }
    std::uint64_t paired() const noexcept {
        return paired_.load(std::memory_order_relaxed);
    }

  private:
    std::atomic<std::uintptr_t> caller_{};
    std::atomic<std::uint32_t> failure_{1};
    std::atomic<std::uint64_t> paired_{};
};
} // namespace dstorage_guard
