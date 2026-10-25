#pragma once
#include <elf.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Read ELF metadata once, before LSPlant suspends ART threads. Resolution never
// calls JNI, allocates executable memory, or performs dlopen while ART is stopped.
class ArtSymbols {
    std::vector<std::pair<std::string, void*>> symbols_;
public:
    bool load() {
        std::ifstream maps("/proc/self/maps");
        std::string line, path;
        uintptr_t base = 0;
        while (std::getline(maps, line)) {
            if (line.find("/libart.so") == std::string::npos) continue;
            std::istringstream parts(line);
            std::string range, perms, offset, device, inode;
            parts >> range >> perms >> offset >> device >> inode >> path;
            if (std::strtoull(offset.c_str(), nullptr, 16) != 0) continue;
            base = std::strtoull(range.c_str(), nullptr, 16);
            break;
        }
        if (!base || path.empty()) return false;
        const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        struct stat st {};
        if (fstat(fd, &st) != 0 || st.st_size < sizeof(Elf64_Ehdr)) { close(fd); return false; }
        const size_t length = st.st_size;
        auto* bytes = static_cast<const unsigned char*>(mmap(nullptr, length, PROT_READ, MAP_PRIVATE, fd, 0));
        close(fd);
        if (bytes == MAP_FAILED) return false;
        auto valid = [length](size_t start, size_t size) { return start <= length && size <= length - start; };
        const auto* elf = reinterpret_cast<const Elf64_Ehdr*>(bytes);
        bool good = std::memcmp(elf->e_ident, ELFMAG, SELFMAG) == 0 && elf->e_ident[EI_CLASS] == ELFCLASS64 &&
            elf->e_shentsize == sizeof(Elf64_Shdr) && valid(elf->e_shoff, size_t(elf->e_shnum) * sizeof(Elf64_Shdr));
        if (good) {
            const auto* sections = reinterpret_cast<const Elf64_Shdr*>(bytes + elf->e_shoff);
            for (size_t i = 0; i < elf->e_shnum; ++i) {
                const auto& section = sections[i];
                if ((section.sh_type != SHT_SYMTAB && section.sh_type != SHT_DYNSYM) ||
                    section.sh_entsize != sizeof(Elf64_Sym) || section.sh_link >= elf->e_shnum ||
                    !valid(section.sh_offset, section.sh_size)) continue;
                const auto& strings = sections[section.sh_link];
                if (!valid(strings.sh_offset, strings.sh_size)) continue;
                const char* names = reinterpret_cast<const char*>(bytes + strings.sh_offset);
                const auto* entries = reinterpret_cast<const Elf64_Sym*>(bytes + section.sh_offset);
                for (size_t n = 0; n < section.sh_size / sizeof(Elf64_Sym); ++n) {
                    const auto& symbol = entries[n];
                    if (symbol.st_shndx == SHN_UNDEF || !symbol.st_value || symbol.st_name >= strings.sh_size) continue;
                    const char* name = names + symbol.st_name;
                    if (!memchr(name, 0, strings.sh_size - symbol.st_name)) continue;
                    symbols_.emplace_back(name, reinterpret_cast<void*>(base + symbol.st_value));
                }
            }
        }
        munmap(const_cast<unsigned char*>(bytes), length);
        return !symbols_.empty();
    }
    void* exact(std::string_view name) const {
        for (const auto& symbol : symbols_) if (symbol.first == name) return symbol.second;
        return nullptr;
    }
    void* prefix(std::string_view name) const {
        for (const auto& symbol : symbols_) if (std::string_view(symbol.first).starts_with(name)) return symbol.second;
        return nullptr;
    }
};
