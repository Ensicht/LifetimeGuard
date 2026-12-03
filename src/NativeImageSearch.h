// 启动时只读 PE 代码段。定位签名后由调用者验证资源类型、字段和调用关系。
#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace dstorage_guard {

class NativeCodePattern {
    std::array<std::uint8_t, 128> bytes_{};
    std::array<bool, 128> fixed_{};
    std::size_t size_{}, anchor_{}, run_{};

    static unsigned digit(char value) noexcept {
        return value <= '9' ? value - '0' : value - 'a' + 10U;
    }
public:
    explicit NativeCodePattern(const char* hex) noexcept {
        std::size_t run{};
        const auto length = std::strlen(hex);
        if (length % 2 || length / 2 > bytes_.size()) return;
        size_ = length / 2;
        for (std::size_t i = 0; i < size_; ++i) {
            fixed_[i] = hex[i*2] != '?';
            if (fixed_[i]) {
                bytes_[i] = static_cast<std::uint8_t>((digit(hex[i*2]) << 4U) | digit(hex[i*2+1]));
                if (++run > run_) {
                    anchor_ = i + 1 - run;
                    run_ = run;
                }
            } else run = 0;
        }
    }
    std::size_t size() const noexcept { return size_; }
    bool matches(const std::uint8_t* bytes) const noexcept {
        if (!run_) return false;
        for (std::size_t i = 0; i < size_; ++i)
            if (fixed_[i] && bytes[i] != bytes_[i]) return false;
        return true;
    }

    template<class Visitor>
    bool visit(const std::uint8_t* bytes, std::size_t size, Visitor&& visitor) const {
        if (!run_ || size < size_) return true;
        const auto* end = bytes + size - size_ + anchor_ + 1;
        auto* from = bytes + anchor_;
        while (from < end) {
            const auto* at = static_cast<const std::uint8_t*>(std::memchr(from,bytes_[anchor_],end-from));
            if (!at) break;
            if (std::memcmp(at,bytes_.data()+anchor_,run_) == 0 && matches(at-anchor_) &&
                !visitor(at-anchor_)) return false;
            from = at + 1;
        }
        return true;
    }
};

class NativeImageSearch {
    const std::uint8_t* base_{};
    std::size_t size_{};
    std::array<IMAGE_SECTION_HEADER, 96> sections_{};
    unsigned count_{};
    IMAGE_DATA_DIRECTORY unwind_{};

    static bool read_at(const void* address, void* out, std::size_t count) noexcept {
        SIZE_T read{};
        return address && ReadProcessMemory(GetCurrentProcess(),address,out,count,&read) && read == count;
    }
public:
    explicit NativeImageSearch(const void* image) : base_(static_cast<const std::uint8_t*>(image)) {
        IMAGE_DOS_HEADER dos{};
        IMAGE_NT_HEADERS64 nt{};
        if (!read_at(base_,&dos,sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
            dos.e_lfanew <= 0 || dos.e_lfanew > 0x10000 ||
            !read_at(base_+dos.e_lfanew,&nt,sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE ||
            nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
            nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return;
        size_ = nt.OptionalHeader.SizeOfImage;
        if (nt.OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_EXCEPTION)
            unwind_=nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        const auto start = static_cast<std::size_t>(dos.e_lfanew) + offsetof(IMAGE_NT_HEADERS64,OptionalHeader) +
            nt.FileHeader.SizeOfOptionalHeader;
        const auto n = nt.FileHeader.NumberOfSections;
        if (!n || n > sections_.size() || !read(start,sections_.data(),n*sizeof(IMAGE_SECTION_HEADER))) return;
        count_ = n;
    }
    std::size_t size() const noexcept { return size_; }
    std::uintptr_t base() const noexcept { return reinterpret_cast<std::uintptr_t>(base_); }
    bool read(std::uintptr_t rva, void* out, std::size_t bytes) const noexcept {
        return rva && rva < size_ && bytes <= size_-rva && read_at(base_+rva,out,bytes);
    }
    bool in_section(std::uintptr_t rva, DWORD flags) const noexcept {
        for (unsigned i=0; i<count_; ++i) {
            const auto& s = sections_[i];
            if ((s.Characteristics&flags)==flags && rva>=s.VirtualAddress &&
                rva-s.VirtualAddress<s.Misc.VirtualSize) return true;
        }
        return false;
    }
    // 非叶调用入口必须是 PE 展开表记录的函数起点，不能是同一段内的任意指针。
    bool function_entry(std::uintptr_t rva) const noexcept {
        if (!in_section(rva,IMAGE_SCN_MEM_EXECUTE)) return false;
        std::size_t lo=0, hi=unwind_.Size/sizeof(RUNTIME_FUNCTION);
        while (lo<hi) {
            const auto mid=lo+(hi-lo)/2;
            RUNTIME_FUNCTION row{};
            if (!read(unwind_.VirtualAddress+mid*sizeof(row),&row,sizeof(row))) return false;
            if (rva<row.BeginAddress) hi=mid;
            else if (rva>row.BeginAddress) lo=mid+1;
            else return rva<row.EndAddress;
        }
        return false;
    }
    bool matches(std::uintptr_t rva, const NativeCodePattern& pattern) const noexcept {
        std::array<std::uint8_t,128> bytes{};
        return pattern.size() && read(rva,bytes.data(),pattern.size()) && pattern.matches(bytes.data());
    }
    std::uintptr_t relative(std::uintptr_t displacement) const noexcept {
        std::int32_t rel{};
        if (!read(displacement,&rel,sizeof(rel))) return 0;
        const auto at = static_cast<std::int64_t>(displacement) + 4 + rel;
        return at>0 && static_cast<std::uint64_t>(at)<size_ ? static_cast<std::uintptr_t>(at) : 0;
    }
    template<class Accept>
    std::uintptr_t unique(const NativeCodePattern& pattern, Accept&& accept) const {
        std::uintptr_t found{};
        for (unsigned i=0; i<count_; ++i) {
            const auto& section=sections_[i];
            if (!(section.Characteristics&IMAGE_SCN_MEM_EXECUTE) || section.VirtualAddress>=size_) continue;
            const auto* start=base_+section.VirtualAddress;
            const auto* end=start+std::min<std::size_t>(section.Misc.VirtualSize,size_-section.VirtualAddress);
            while (start<end) {
                MEMORY_BASIC_INFORMATION info{};
                if (!VirtualQuery(start,&info,sizeof(info))) break;
                const auto* limit=std::min(end,static_cast<const std::uint8_t*>(info.BaseAddress)+info.RegionSize);
                if (limit<=start) break;
                if (info.State==MEM_COMMIT && !(info.Protect&(PAGE_GUARD|PAGE_NOACCESS))) {
                    if (!pattern.visit(start,limit-start,[&](const auto* address) {
                        const auto rva=static_cast<std::uintptr_t>(address-base_);
                        if (!accept(rva)) return true;
                        if (found) return false;
                        found=rva;
                        return true;
                    })) return 0;
                }
                start=limit;
            }
        }
        return found;
    }
};

} // namespace dstorage_guard
