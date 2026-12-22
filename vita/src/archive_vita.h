#pragma once
// PS Vita replacement for the mmap-backed Archive in native/runtime.cpp.
// The Vita has no mmap, and loading every MPQ in RAM would exhaust the
// application budget, so each read goes straight to the file instead.
// A CD's INSTALL.EXE holds its MPQ after the installer: the archive starts at the
// first 512-byte boundary that has an MPQ header, in the first 4 MB.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

struct Archive {
	SceUID fd = -1;
	size_t size = 0;
	size_t base = 0;  // where the MPQ starts in the file

	Archive() = default;
	Archive(const Archive&) = delete;
	Archive& operator=(const Archive&) = delete;
	~Archive() { close(); }

	bool ready() const { return fd >= 0; }

	void close() {
		if (fd >= 0) sceIoClose(fd);
		fd = -1;
		size = base = 0;
	}

	void open(const std::string& path) {
		close();
		if (path.empty()) return;
		SceUID opened = sceIoOpen(path.c_str(), SCE_O_RDONLY, 0);
		if (opened < 0) throw std::runtime_error("Cannot open " + path);
		SceOff length = sceIoLseek(opened, 0, SCE_SEEK_END);
		// size_t is 32 bits here: refuse anything it cannot describe.
		if (length < 32 || length > 0x7fffffff) {
			sceIoClose(opened);
			throw std::runtime_error("Invalid archive");
		}
		fd = opened;
		size = size_t(length);
		for (size_t at = 0; at + 32 <= size && at <= (4u << 20); at += 512) {
			char magic[4];
			if (sceIoPread(fd, magic, 4, SceOff(at)) != 4) break;
			if (!memcmp(magic, "MPQ\x1a", 4)) {
				base = at;
				size -= at;
				break;
			}
		}
	}

	void read(void* dest, size_t offset, size_t count) const {
		if (!ready() || offset > size || count > size - offset)
			throw std::runtime_error("Archive read outside bounds");
		auto* out = static_cast<uint8_t*>(dest);
		while (count) {
			int got = sceIoPread(fd, out, count, SceOff(base + offset));
			if (got <= 0) throw std::runtime_error("Archive read failed");
			out += got;
			offset += size_t(got);
			count -= size_t(got);
		}
	}
};
