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

#ifndef RME_CREATURES_H_
#define RME_CREATURES_H_

#include "outfit.h"

#include <string>
#include <map>
#include <functional>
#include <memory>
#include <vector>

class CreatureType;
class CreatureBrush;

class CreatureType {
public:
	CreatureType();
	CreatureType(const CreatureType& ct);
	CreatureType& operator=(const CreatureType& ct);
	~CreatureType();

	bool isNpc;
	bool missing;
	bool in_other_tileset;
	bool standard;
	std::string name;
	Outfit outfit;
	CreatureBrush* brush;

	static CreatureType* loadFromXML(pugi::xml_node node, wxArrayString& warnings);
	static CreatureType* loadFromOTXML(const FileName& filename, pugi::xml_document& node, wxArrayString& warnings);
};

typedef std::map<std::string, CreatureType*> CreatureMap;

class CreatureDatabase {
protected:
	CreatureMap creature_map;

public:
	typedef CreatureMap::iterator iterator;
	typedef CreatureMap::const_iterator const_iterator;

	struct ImportedCreatureRecord {
		std::string normalizedName;
		std::string name;
		bool isNpc = false;
		Outfit outfit;
	};
	using ImportedCreatureList = std::vector<ImportedCreatureRecord>;

	CreatureDatabase();
	~CreatureDatabase();

	void clear();
	void swap(CreatureDatabase& other) noexcept;

	// Monsters and NPCs live in separate namespaces (the server keeps them apart too):
	// a monster and an NPC may share a name and still look different.
	static std::string makeKey(const std::string& name, bool isNpc);
	// Exact lookup: only the requested kind.
	CreatureType* find(const std::string& name, bool isNpc);
	// Requested kind first, then the other kind with the same name.
	CreatureType* get(const std::string& name, bool isNpc);
	// Kind-agnostic lookup (monster first, then NPC), for callers without a kind.
	CreatureType* operator[](const std::string& name);
	CreatureType* addMissingCreatureType(const std::string& name, bool isNpc);
	CreatureType* addCreatureType(const std::string& name, bool isNpc, const Outfit& outfit);
	void applyWorkspaceCreature(std::unique_ptr<CreatureType> creatureType, bool standard = true);

	bool hasMissing() const;
	size_t size() const {
		return creature_map.size();
	}
	iterator begin() {
		return creature_map.begin();
	}
	iterator end() {
		return creature_map.end();
	}

	using ImportProgress = std::function<void(const wxString&)>;
	bool loadFromXML(const FileName& filename, bool standard, wxString& error, wxArrayString& warnings, const ImportProgress& progress = {});
	bool importXMLFromOT(const FileName& filename, wxString& error, wxArrayString& warnings);
	bool importLuaFromOT(const FileName& filename, wxString& error, wxArrayString& warnings);
	bool importMonstersFromLuaDir(const wxString& directory, wxString& error, wxArrayString& warnings, const ImportProgress& progress = {}, bool updatePalettes = true, ImportedCreatureList* importedList = nullptr);
	bool importNpcsFromLuaDir(const wxString& directory, wxString& error, wxArrayString& warnings, const ImportProgress& progress = {}, bool updatePalettes = true, ImportedCreatureList* importedList = nullptr);
	// TFS layout (src/npc.cpp): XML NPCs are data/npc/<name>.xml (the spawn name is the
	// file name); Lua NPCs come only from the folders the configured npcSystem loads
	// (luaSubdirectories, relative to the npc folder). Lua registrations win over XML.
	bool importTfsNpcs(const wxString& npcDirectory, const std::vector<wxString>& luaSubdirectories, wxString& error, wxArrayString& warnings, const ImportProgress& progress = {}, bool updatePalettes = true, ImportedCreatureList* importedList = nullptr);
	// TFS scripts loader (src/script.cpp): skips the top-level lib/ and events/ folders
	// and every file whose name contains '#'.
	bool importTfsMonsters(const wxString& directory, wxString& error, wxArrayString& warnings, const ImportProgress& progress = {}, bool updatePalettes = true, ImportedCreatureList* importedList = nullptr);

	bool saveToXML(const FileName& filename);
};

extern CreatureDatabase g_creatures;

#endif
