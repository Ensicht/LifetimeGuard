#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "../src/NativeTaskHookSpec.h"

namespace {

struct ImageView {
    const std::uint8_t* bytes{};
    std::size_t size{};
    const IMAGE_NT_HEADERS64* nt{};
    const IMAGE_SECTION_HEADER* sections{};
};

const std::uint8_t* rva_to_pointer(
    const ImageView& image, std::uint32_t rva, std::size_t size) {
    if (rva < image.nt->OptionalHeader.SizeOfHeaders &&
        static_cast<std::size_t>(rva) + size <= image.size) {
        return image.bytes + rva;
    }
    for (unsigned index = 0;
         index < image.nt->FileHeader.NumberOfSections; ++index) {
        const auto& section = image.sections[index];
        const auto section_size = section.Misc.VirtualSize >
                section.SizeOfRawData
            ? section.Misc.VirtualSize
            : section.SizeOfRawData;
        if (rva < section.VirtualAddress ||
            rva - section.VirtualAddress > section_size ||
            size > section_size - (rva - section.VirtualAddress)) {
            continue;
        }
        const auto file_offset = static_cast<std::size_t>(
            section.PointerToRawData) + (rva - section.VirtualAddress);
        return file_offset <= image.size && size <= image.size - file_offset
            ? image.bytes + file_offset
            : nullptr;
    }
    return nullptr;
}

bool masked_match(
    const std::uint8_t* address, const std::uint8_t* pattern,
    const char* mask, std::size_t size) {
    for (std::size_t index = 0; index < size; ++index) {
        if (mask[index] == 'x' && address[index] != pattern[index]) {
            return false;
        }
    }
    return true;
}

std::size_t count_executable_pattern(
    const ImageView& image, const std::uint8_t* pattern,
    const char* mask, std::size_t pattern_size, std::uint32_t& matched_rva) {
    std::size_t count{};
    for (unsigned section_index = 0;
         section_index < image.nt->FileHeader.NumberOfSections;
         ++section_index) {
        const auto& section = image.sections[section_index];
        if ((section.Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0 ||
            section.SizeOfRawData < pattern_size) {
            continue;
        }
        const auto* start = image.bytes + section.PointerToRawData;
        for (std::size_t offset = 0;
             offset + pattern_size <= section.SizeOfRawData; ++offset) {
            if (masked_match(start+offset,pattern,mask,pattern_size)) {
                matched_rva=section.VirtualAddress+static_cast<std::uint32_t>(offset);
                ++count;
            }
        }
    }
    return count;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) {
        std::printf("usage: DStorageResourceSignatureVerifier <game-exe>\n");
        return 2;
    }
    const auto file = CreateFileW(
        argv[1], GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        std::printf("FAIL: CreateFile error=%lu\n", GetLastError());
        return 3;
    }
    LARGE_INTEGER file_size{};
    if (!GetFileSizeEx(file, &file_size) || file_size.QuadPart <= 0) {
        CloseHandle(file);
        return 4;
    }
    const auto mapping = CreateFileMappingW(
        file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (mapping == nullptr) {
        CloseHandle(file);
        std::printf("FAIL: CreateFileMapping error=%lu\n", GetLastError());
        return 5;
    }
    const auto* bytes = static_cast<const std::uint8_t*>(MapViewOfFile(
        mapping, FILE_MAP_READ, 0, 0, 0));
    CloseHandle(mapping);
    CloseHandle(file);
    if (bytes == nullptr) {
        std::printf("FAIL: MapViewOfFile error=%lu\n", GetLastError());
        return 5;
    }
    const auto size = static_cast<std::size_t>(file_size.QuadPart);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
        static_cast<std::size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) >
            size) {
        UnmapViewOfFile(bytes);
        return 6;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        bytes + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        UnmapViewOfFile(bytes);
        return 7;
    }
    const ImageView image{
        bytes, size, nt, IMAGE_FIRST_SECTION(nt)};

    constexpr std::uint8_t ready_pattern[] = {
        0x80, 0xB9, 0x20, 0x01, 0x00, 0x00, 0x00, 0x74,
        0x17, 0x48, 0x8B, 0x81, 0x28, 0x01, 0x00, 0x00,
        0x48, 0x85, 0xC0, 0x74, 0x0E, 0x48, 0x39, 0x81,
        0x30, 0x01, 0x00, 0x00, 0x0F, 0x94, 0xC0, 0xC3,
        0x31, 0xC0, 0xC3, 0xB0, 0x01, 0xC3,
    };
    constexpr char ready_mask[] =
        "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx";
    constexpr std::uint8_t finalizer_pattern[] = {
        0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC,
        0x28, 0x48, 0x89, 0xCE, 0x48, 0x8B, 0x05, 0x00,
        0x00, 0x00, 0x00, 0x48, 0x8B, 0x78, 0x18, 0x48,
        0x8B, 0x51, 0x70, 0x48, 0x89, 0xF9,
    };
    constexpr char finalizer_mask[] = "xxxxxxxxxxxxxxx????xxxxxxxxxxx";
    constexpr std::uint8_t worker_pattern[] = {
        0x48, 0x8B, 0x4D, 0x50, 0x48, 0x8B, 0x01, 0x45,
        0x31, 0xED, 0x31, 0xD2, 0xFF, 0x50, 0x38, 0x84,
        0xC0, 0x74, 0x0D, 0x48, 0x8B, 0x45, 0x00, 0x48,
        0x89, 0xE9, 0xFF, 0x50, 0x58, 0x41, 0x89, 0xC5,
        0x48, 0x8B, 0x4D, 0x50, 0x48, 0x85, 0xC9, 0x74,
        0x12, 0x48, 0x8B, 0x01, 0xBA, 0x01, 0x00, 0x00,
        0x00, 0xFF, 0x10, 0x48, 0xC7, 0x45, 0x50, 0x00,
        0x00, 0x00, 0x00, 0x45, 0x84, 0xED, 0x74, 0x06,
        0xC6, 0x45, 0x38, 0x01,
    };
    constexpr char worker_mask[] =
        "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx";
    static_assert(sizeof(ready_pattern) + 1 == sizeof(ready_mask));
    static_assert(sizeof(finalizer_pattern) + 1 == sizeof(finalizer_mask));
    static_assert(sizeof(worker_pattern) + 1 == sizeof(worker_mask));

    std::uint32_t ready_rva{}, finalizer_rva{}, worker_rva{}, submit_rva{};
    const auto ready_count=count_executable_pattern(image,ready_pattern,ready_mask,sizeof(ready_pattern),ready_rva);
    const auto finalizer_count=count_executable_pattern(image,finalizer_pattern,finalizer_mask,sizeof(finalizer_pattern),finalizer_rva);
    const auto worker_count=count_executable_pattern(image,worker_pattern,worker_mask,sizeof(worker_pattern),worker_rva);
    using namespace dstorage_guard;
    char submit_mask[sizeof(task_submit_signature)+1]{};
    std::memset(submit_mask,'x',sizeof(task_submit_signature));
    const auto submit_count=count_executable_pattern(image,task_submit_signature,submit_mask,
                                                      sizeof(task_submit_signature),submit_rva);
    const auto expected_base=nt->OptionalHeader.ImageBase;
    std::size_t owner_tables{};
    std::size_t task_tables{};
    std::size_t ready_data_references{}, near_calls_or_jumps{};
    for (unsigned s = 0; s < nt->FileHeader.NumberOfSections; ++s) {
        const auto& section = image.sections[s];
        if (section.Characteristics & IMAGE_SCN_MEM_EXECUTE) {
            const auto* code = bytes + section.PointerToRawData;
            for (std::size_t offset = 0; offset + 5 <= section.SizeOfRawData; ++offset) {
                if (code[offset] != 0xE8 && code[offset] != 0xE9) { continue; }
                std::int32_t relative{};
                std::memcpy(&relative, code + offset + 1, sizeof(relative));
                const auto destination = static_cast<std::int64_t>(section.VirtualAddress) + offset + 5 + relative;
                near_calls_or_jumps += destination == ready_rva;
            }
        }
        if (!(section.Characteristics & IMAGE_SCN_MEM_READ) || (section.Characteristics & IMAGE_SCN_MEM_EXECUTE)) { continue; }
        const auto* start = bytes + section.PointerToRawData;
        for (std::size_t offset = 0; offset + sizeof(void*) <= section.SizeOfRawData; offset += sizeof(void*)) {
            std::uint64_t value{};
            std::memcpy(&value, start + offset, sizeof(value));
            ready_data_references += value == expected_base + ready_rva;
        }
        for (std::size_t offset = 0; offset + 13 * sizeof(void*) <= section.SizeOfRawData; offset += sizeof(void*)) {
            std::uint64_t candidate_ready{}, candidate_submit{};
            std::memcpy(&candidate_ready, start + offset + 0x38, sizeof(candidate_ready));
            std::memcpy(&candidate_submit, start + offset + 0x40, sizeof(candidate_submit));
            task_tables += candidate_ready == expected_base + ready_rva &&
                candidate_submit == expected_base + submit_rva;
            if (offset+96>section.SizeOfRawData) continue;
            std::uint64_t fields[12]{};
            std::memcpy(fields,start+offset,sizeof(fields));
            if (fields[11]!=expected_base+finalizer_rva || fields[10]<expected_base ||
                fields[6]<expected_base) continue;
            const auto owner=static_cast<std::uint32_t>(fields[6]-expected_base);
            const auto* bind=rva_to_pointer(image,owner+0x39,10);
            const auto* ready_code=rva_to_pointer(image,static_cast<std::uint32_t>(fields[10]-expected_base),4);
            if (!bind || !ready_code || std::memcmp(bind,"\x48\x8d\x05",3) ||
                std::memcmp(bind+7,"\x48\x89\x01",3) || std::memcmp(ready_code,"\x8a\x41\x38\xc3",4)) continue;
            std::int32_t displacement{};
            std::memcpy(&displacement,bind+3,4);
            const auto bound=static_cast<std::int64_t>(owner)+0x40+displacement;
            if (bound==static_cast<std::int64_t>(section.VirtualAddress+offset)) ++owner_tables;
        }
    }
    const bool passed=task_tables==1 && owner_tables==1 && ready_data_references==1 &&
        near_calls_or_jumps==0 && ready_count==1 && finalizer_count==1 && worker_count==1 && submit_count==1;
    std::printf("resource_signature_verifier=%s ready=%x finalizer=%x worker=%x submit=%x "
                "task_table_count=%zu texture_owner_count=%zu ready_references=%zu direct_ready_calls=%zu\n",
                passed ? "PASS" : "FAIL",ready_rva,finalizer_rva,worker_rva,submit_rva,task_tables,
                owner_tables,ready_data_references,near_calls_or_jumps);
    UnmapViewOfFile(bytes);
    return passed ? 0 : 8;
}
