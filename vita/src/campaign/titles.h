#pragma once
// The missions' titles in the language of the data. missions.json gives them in English. A map
// gives its own at the head of its objectives (TERRAN 1: "WASTELAND", in capitals), and a Brood
// War map also as its name (SPRP), accents and case included ("Coup d'Envoi"); the StarCraft
// maps' names are left over from the editor ("T1) Wasteland", "Untitled Scenario"). The maps are
// read once per archive, kept in a file (titles.txt) while the archives keep their names and
// sizes; an archive in English keeps missions.json's titles.
#include "../text.h"
#include "missions.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace vita_campaign {

inline std::string trimmed(const std::string& s) {
	size_t start = 0, end = s.size();
	while (start < end && (s[start] == ' ' || s[start] == '\t')) ++start;
	while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t')) --end;
	return s.substr(start, end - start);
}

// Capitals without accents (cp1252), to compare titles written differently.
inline std::string folded(const std::string& s) {
	static const char kLatin[] = "AAAAAAAC" "EEEEIIII" "DNOOOOOx" "OUUUUYTs" "aaaaaaac" "eeeeiiii" "dnooooo/" "ouuuuyty";
	std::string out;
	for (unsigned char c : trimmed(s)) {
		if (c == 0x8c || c == 0x9c) out += "OE";
		else out += char(std::toupper(c >= 0xc0 ? (unsigned char)kLatin[c - 0xc0] : c));
	}
	return out;
}

// The title between quotes of an objectives text: WORD NUMBER: "TITLE", or nothing.
inline std::string quoted_title(const std::string& s) {
	size_t i = 0;
	auto spaces = [&] { while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i; };
	spaces();
	const size_t word = i;
	while (i < s.size() && (std::isalpha((unsigned char)s[i]) || (unsigned char)s[i] >= 0xc0)) ++i;
	if (i == word || i == s.size() || s[i] != ' ') return "";
	spaces();
	const size_t number = i;
	while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
	if (i == number) return "";
	spaces();
	if (i == s.size() || s[i] != ':') return "";
	++i;
	spaces();
	if (i == s.size() || s[i] != '"') return "";
	const size_t start = ++i;
	while (i < s.size() && s[i] != '"' && s[i] != '\r' && s[i] != '\n') ++i;
	if (i == s.size() || s[i] != '"') return "";
	return trimmed(s.substr(start, i - start));
}

struct MapTitles {
	std::string quoted, name;  // the objectives' title; the map's name without its "T1) "
};

// A scenario.chk's titles (cp1252). The last section of a kind counts, as in the game.
inline MapTitles map_titles(const uint8_t* chk, size_t size) {
	const uint8_t* str = nullptr;
	size_t str_size = 0;
	int name_index = 0;
	for (size_t at = 0; at + 8 <= size;) {
		int32_t length;
		memcpy(&length, chk + at + 4, 4);
		if (length < 0) break;
		const uint8_t* body = chk + at + 8;
		const size_t n = std::min(size_t(length), size - at - 8);
		if (!memcmp(chk + at, "STR ", 4)) {
			str = body;
			str_size = n;
		} else if (!memcmp(chk + at, "SPRP", 4) && n >= 2) {
			name_index = body[0] | body[1] << 8;
		}
		at += 8 + size_t(length);
	}
	MapTitles out;
	if (!str || str_size < 2) return out;
	const int count = str[0] | str[1] << 8;
	auto string_at = [&](int index) {  // from 1; control characters left out, lines kept
		std::string s;
		if (index < 1 || index > count || size_t(index) * 2 + 2 > str_size) return s;
		for (size_t i = size_t(str[index * 2] | str[index * 2 + 1] << 8); i < str_size && str[i]; ++i)
			if (str[i] >= 32 || str[i] == '\r' || str[i] == '\n') s += char(str[i]);
		return s;
	};
	for (int i = 1; i <= count && out.quoted.empty(); ++i) out.quoted = quoted_title(string_at(i));
	std::string name = string_at(name_index);
	size_t skip = 0;  // "T1) ", "P10) "
	if (!name.empty() && std::isalpha((unsigned char)name[0])) {
		size_t i = 1;
		while (i < name.size() && name[i] >= '0' && name[i] <= '9') ++i;
		if (i > 1 && i < name.size() && name[i] == ')') skip = i + 1;
	}
	out.name = trimmed(name.substr(skip));
	return out;
}

class Titles {
public:
	using Reader = std::function<std::vector<uint8_t>(const Mission&)>;  // a mission's scenario.chk, or nothing

	// archives: the campaign archives of now (StarCraft, Brood War; empty when absent). Reads their
	// maps again when they changed; true then.
	bool refresh(const std::string (&archives)[2], const Reader& chk) {
		if (archives[0] == read_from[0] && archives[1] == read_from[1]) return false;
		read_from[0] = archives[0];
		read_from[1] = archives[1];
		titles.clear();
		translated[0] = translated[1] = false;
		std::map<int, MapTitles> found;
		int quoted[2] = {}, other[2] = {};
		for (const Mission& m : vita_missions::kMissions) {
			if (archives[m.expansion].empty()) continue;
			const std::vector<uint8_t> bytes = chk(m);
			if (bytes.empty()) continue;
			const MapTitles t = map_titles(bytes.data(), bytes.size());
			if (!t.quoted.empty()) {
				++quoted[m.expansion];
				other[m.expansion] += folded(t.quoted) != folded(m.title);
			}
			found[m.code] = t;
		}
		for (int e = 0; e != 2; ++e) translated[e] = other[e] * 2 > quoted[e];  // most titles not missions.json's
		for (const auto& entry : found) {
			const Mission& m = *find_mission(entry.first);
			const MapTitles& t = entry.second;
			if (!translated[m.expansion]) continue;
			std::string title;
			if (!t.quoted.empty()) title = folded(t.name) == folded(t.quoted) ? t.name : t.quoted;
			else if (m.expansion && !t.name.empty() && folded(t.name) != "UNTITLED SCENARIO") title = t.name;
			if (!title.empty()) titles[m.code] = title;
		}
		return true;
	}

	// The title to show (cp1252): the map's in its language, else missions.json's, translated by
	// the interface when the map has none (the tutorial's).
	std::string operator()(const Mission& m) const {
		const auto found = titles.find(m.code);
		if (found != titles.end()) return found->second;
		return translated[m.expansion] ? vita_text::tr(m.title) : vita_text::cp1252(m.title);
	}

	size_t count() const { return titles.size(); }

	// The titles kept in `cache` for these archives' keys (their names and sizes): true when it
	// holds them, which then count as read.
	bool load(const std::string& cache, const std::string (&archives)[2], const std::string (&keys)[2]) {
		FILE* f = fopen(cache.c_str(), "rb");
		if (!f) return false;
		std::string text;
		char buffer[4096];
		for (size_t n; (n = fread(buffer, 1, sizeof buffer, f)) != 0;) text.append(buffer, n);
		fclose(f);
		std::vector<std::string> lines;
		for (size_t at = 0; at < text.size();) {
			size_t end = text.find('\n', at);
			if (end == std::string::npos) end = text.size();
			lines.push_back(text.substr(at, end - at));
			at = end + 1;
		}
		if (lines.size() < 4 || lines[0] != kHeader || lines[1] != keys[0] || lines[2] != keys[1] || lines[3].size() != 2) return false;
		titles.clear();
		translated[0] = lines[3][0] == '1';
		translated[1] = lines[3][1] == '1';
		for (size_t i = 4; i < lines.size(); ++i) {
			const size_t tab = lines[i].find('\t');
			if (tab == std::string::npos) continue;
			titles[atoi(lines[i].c_str())] = lines[i].substr(tab + 1);
		}
		read_from[0] = archives[0];
		read_from[1] = archives[1];
		return true;
	}

	void save(const std::string& cache, const std::string (&keys)[2]) const {
		const std::string temporary = cache + ".new";
		FILE* f = fopen(temporary.c_str(), "wb");
		if (!f) return;
		fprintf(f, "%s\n%s\n%s\n%d%d\n", kHeader, keys[0].c_str(), keys[1].c_str(), int(translated[0]), int(translated[1]));
		for (const auto& entry : titles) fprintf(f, "%d\t%s\n", entry.first, entry.second.c_str());
		const bool ok = fclose(f) == 0;
		remove(cache.c_str());
		if (ok) rename(temporary.c_str(), cache.c_str());
	}

private:
	static constexpr const char* kHeader = "StarDroid titles 1";
	std::string read_from[2] = {"-", "-"};  // nothing read yet
	std::map<int, std::string> titles;
	bool translated[2] = {};
};

inline Titles& titles() {
	static Titles instance;
	return instance;
}

inline std::string mission_title(const Mission& m) { return titles()(m); }

}  // namespace vita_campaign
