#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "assets/objects_database.h"
#include "game/game_state.h"

// Retain the original layers for editing. A spawn marker can cover any terrain.
// The object database must outlive these references.
struct MapCell {
    const ObjectPrototype* terrain = nullptr;
    const ObjectPrototype* object = nullptr;

    bool operator==(const MapCell& other) const { return terrain == other.terrain && object == other.object; }
};

class MapLoader {
  public:
    // The host alone resolves loot. The guest only needs the map layers and object seeds.
    static bool IsBoundedPng(const std::vector<uint8_t>& bytes);
    bool LoadReceived(const std::vector<uint8_t>& terrain, const std::vector<uint8_t>* objects,
                      const ObjectsDatabase* objects_db, MapData& out_map) const;
    bool Load(const std::string& image_path, const ObjectsDatabase* objects_db, MapData& out_map,
              std::vector<MapCell>* source = nullptr) const;
};
