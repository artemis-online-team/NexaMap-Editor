//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Remere's Map Editor is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.
//////////////////////////////////////////////////////////////////////

#ifndef RME_LUA_PARSER_H_
#define RME_LUA_PARSER_H_

#include "outfit.h"

#include <cctype>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <algorithm>

namespace LuaParser {

inline std::string parseCreateCall(std::string_view content, std::string_view funcName) {
	size_t pos = content.find(funcName);
	if (pos == std::string::npos) {
		return "";
	}
	pos += funcName.size();
	while (pos < content.size() && (content[pos] == ' ' || content[pos] == '\t')) {
		++pos;
	}
	if (pos >= content.size() || content[pos] != '(') {
		return "";
	}
	++pos;
	while (pos < content.size() && (content[pos] == ' ' || content[pos] == '\t' || content[pos] == '\n' || content[pos] == '\r')) {
		++pos;
	}
	if (pos >= content.size() || content[pos] != '"') {
		return "";
	}
	++pos;
	size_t nameStart = pos;
	while (pos < content.size() && content[pos] != '"') {
		++pos;
	}
	if (pos >= content.size()) {
		return "";
	}
	return std::string(content.substr(nameStart, pos - nameStart));
}

inline std::string parseLocalString(std::string_view content, std::string_view varName) {
	std::string pattern = "local ";
	pattern += varName;
	size_t pos = content.find(pattern);
	if (pos == std::string::npos) {
		return "";
	}
	pos += pattern.size();
	while (pos < content.size() && (content[pos] == ' ' || content[pos] == '\t')) {
		++pos;
	}
	if (pos >= content.size() || content[pos] != '=') {
		return "";
	}
	++pos;
	while (pos < content.size() && (content[pos] == ' ' || content[pos] == '\t')) {
		++pos;
	}
	if (pos >= content.size() || content[pos] != '"') {
		return "";
	}
	++pos;
	size_t nameStart = pos;
	while (pos < content.size() && content[pos] != '"') {
		++pos;
	}
	if (pos >= content.size()) {
		return "";
	}
	return std::string(content.substr(nameStart, pos - nameStart));
}

inline int parseField(std::string_view block, std::string_view key) {
	size_t searchFrom = 0;
	while (searchFrom < block.size()) {
		size_t pos = block.find(key, searchFrom);
		if (pos == std::string::npos) {
			return -1;
		}
		size_t afterKey = pos + key.size();
		if (afterKey < block.size() && (std::isalnum(static_cast<unsigned char>(block[afterKey])) || block[afterKey] == '_')) {
			searchFrom = afterKey;
			continue;
		}
		pos = afterKey;
		while (pos < block.size() && (block[pos] == ' ' || block[pos] == '\t')) {
			++pos;
		}
		if (pos >= block.size() || block[pos] != '=') {
			searchFrom = pos;
			continue;
		}
		++pos;
		while (pos < block.size() && (block[pos] == ' ' || block[pos] == '\t')) {
			++pos;
		}
		int val = 0;
		bool found = false;
		while (pos < block.size() && block[pos] >= '0' && block[pos] <= '9') {
			val = val * 10 + (block[pos] - '0');
			found = true;
			++pos;
		}
		if (found) {
			return val;
		}
		searchFrom = pos;
	}
	return -1;
}

inline std::string readFileContent(const std::string& filePath) {
	std::ifstream ifs(filePath, std::ios::binary | std::ios::ate);
	if (!ifs.is_open()) {
		return "";
	}
	auto fileSize = ifs.tellg();
	if (fileSize < 0) {
		return "";
	}
	ifs.seekg(0, std::ios::beg);
	std::string content(static_cast<size_t>(fileSize), '\0');
	if (!ifs.read(&content[0], fileSize)) {
		return "";
	}
	return content;
}

// Replaces every Lua comment ("-- line", "--[[ block ]]", "--[==[ block ]==]") with
// spaces, keeping newlines and every string literal intact, so that commented-out
// declarations (e.g. "--lookType = 1818") are never read as real values. The
// server only sees the uncommented code; the editor must read the same thing.
inline std::string stripComments(std::string_view content) {
	std::string out(content);
	const size_t size = content.size();
	// Returns the level of a long bracket opening at `pos` ("[", "=" * level, "["), or -1.
	auto longBracketLevel = [&](size_t pos, size_t& afterOpen) -> int {
		if (pos >= size || content[pos] != '[') {
			return -1;
		}
		size_t cursor = pos + 1;
		int level = 0;
		while (cursor < size && content[cursor] == '=') {
			++level;
			++cursor;
		}
		if (cursor < size && content[cursor] == '[') {
			afterOpen = cursor + 1;
			return level;
		}
		return -1;
	};
	auto longBracketEnd = [&](size_t from, int level) -> size_t {
		std::string close = "]";
		close.append(static_cast<size_t>(level), '=');
		close += "]";
		const size_t found = content.find(close, from);
		return found == std::string_view::npos ? size : found + close.size();
	};
	auto blank = [&](size_t from, size_t to) {
		for (size_t index = from; index < to && index < size; ++index) {
			if (out[index] != '\n' && out[index] != '\r') {
				out[index] = ' ';
			}
		}
	};

	size_t pos = 0;
	while (pos < size) {
		const char character = content[pos];
		if (character == '-' && pos + 1 < size && content[pos + 1] == '-') {
			size_t afterOpen = 0;
			const int level = longBracketLevel(pos + 2, afterOpen);
			size_t end;
			if (level >= 0) {
				end = longBracketEnd(afterOpen, level);
			} else {
				end = content.find('\n', pos);
				if (end == std::string_view::npos) {
					end = size;
				}
			}
			blank(pos, end);
			pos = end;
			continue;
		}
		if (character == '"' || character == '\'') {
			size_t cursor = pos + 1;
			while (cursor < size && content[cursor] != character && content[cursor] != '\n') {
				if (content[cursor] == '\\') {
					++cursor;
				}
				++cursor;
			}
			pos = std::min(cursor + 1, size);
			continue;
		}
		if (character == '[') {
			size_t afterOpen = 0;
			const int level = longBracketLevel(pos, afterOpen);
			if (level >= 0) {
				pos = longBracketEnd(afterOpen, level);
				continue;
			}
		}
		++pos;
	}
	return out;
}

// All quoted creation calls such as Game.createMonsterType("Name"), in file order,
// as (offset of the call, name). One file may declare several creatures.
inline std::vector<std::pair<size_t, std::string>> parseCreateCalls(std::string_view content, std::string_view funcName) {
	std::vector<std::pair<size_t, std::string>> calls;
	size_t searchFrom = 0;
	while (true) {
		const size_t callPos = content.find(funcName, searchFrom);
		if (callPos == std::string_view::npos) {
			return calls;
		}
		searchFrom = callPos + funcName.size();
		std::string name = parseCreateCall(content.substr(callPos), funcName);
		if (!name.empty()) {
			calls.emplace_back(callPos, std::move(name));
		}
	}
}

// Finds the first outfit declaration ("x.outfit = { ... }" or "x:outfit({ ... })")
// and reads its fields. A declaration without lookType/lookTypeEx is still valid:
// the server then uses lookType 0 (an invisible creature), and so must the editor.
inline bool parseOutfit(std::string_view content, Outfit& outfit) {
	auto isSpace = [](char value) {
		return value == ' ' || value == '\t' || value == '\r' || value == '\n';
	};
	size_t searchFrom = 0;
	while (searchFrom < content.size()) {
		const size_t dotPos = content.find(".outfit", searchFrom);
		const size_t colonPos = content.find(":outfit", searchFrom);
		const size_t outfitPos = std::min(dotPos, colonPos);
		if (outfitPos == std::string_view::npos) {
			return false;
		}
		searchFrom = outfitPos + 7;
		size_t cursor = outfitPos + 7;
		if (cursor < content.size() && (std::isalnum(static_cast<unsigned char>(content[cursor])) || content[cursor] == '_')) {
			continue;
		}
		while (cursor < content.size() && isSpace(content[cursor])) {
			++cursor;
		}
		if (cursor >= content.size() || (content[cursor] != '=' && content[cursor] != '(')) {
			continue;
		}
		++cursor;
		while (cursor < content.size() && isSpace(content[cursor])) {
			++cursor;
		}
		if (cursor >= content.size() || content[cursor] != '{') {
			continue;
		}
		const size_t braceStart = cursor;
		int depth = 1;
		size_t braceEnd = braceStart + 1;
		while (braceEnd < content.size() && depth > 0) {
			if (content[braceEnd] == '{') {
				++depth;
			} else if (content[braceEnd] == '}') {
				--depth;
			}
			++braceEnd;
		}
		if (depth != 0) {
			return false;
		}
		const std::string_view block = content.substr(braceStart, braceEnd - braceStart);

		Outfit parsed;
		int val;
		if ((val = parseField(block, "lookType")) >= 0) {
			parsed.lookType = val;
		}
		if ((val = parseField(block, "lookTypeEx")) >= 0) {
			parsed.lookItem = val;
		}
		if ((val = parseField(block, "lookHead")) >= 0) {
			parsed.lookHead = val;
		}
		if ((val = parseField(block, "lookBody")) >= 0) {
			parsed.lookBody = val;
		}
		if ((val = parseField(block, "lookLegs")) >= 0) {
			parsed.lookLegs = val;
		}
		if ((val = parseField(block, "lookFeet")) >= 0) {
			parsed.lookFeet = val;
		}
		if ((val = parseField(block, "lookAddons")) >= 0) {
			parsed.lookAddon = val;
		}
		if ((val = parseField(block, "lookMount")) >= 0) {
			parsed.lookMount = val;
		}
		if ((val = parseField(block, "lookMountHead")) >= 0) {
			parsed.lookMountHead = val;
		}
		if ((val = parseField(block, "lookMountBody")) >= 0) {
			parsed.lookMountBody = val;
		}
		if ((val = parseField(block, "lookMountLegs")) >= 0) {
			parsed.lookMountLegs = val;
		}
		if ((val = parseField(block, "lookMountFeet")) >= 0) {
			parsed.lookMountFeet = val;
		}
		outfit = parsed;
		return true;
	}
	return false;
}

} // namespace LuaParser

#endif
