#pragma once
/* Stub world for the reference harness: a tile vector and the few queries maps_tiles.cpp makes. */
#include <map>
#include <vector>

#include "heroes.h"
#include "maps.h"
#include "maps_tiles.h"
#include "math_base.h"

class Castle
{
public:
    PlayerColor GetColor() const
    {
        return PlayerColor::NONE;
    }
    bool isFriends( PlayerColor ) const
    {
        return false;
    }
};

struct MapEvent
{
};

class World
{
public:
    int32_t w() const
    {
        return width;
    }
    int32_t h() const
    {
        return height;
    }
    size_t getSize() const
    {
        return tiles.size();
    }
    Maps::Tile & getTile( const int32_t index )
    {
        return tiles[index];
    }
    const Maps::Tile & getTile( const int32_t index ) const
    {
        return tiles[index];
    }
    Maps::Tile & getTile( const int32_t x, const int32_t y )
    {
        return tiles[y * width + x];
    }
    void resetPathfinder()
    {
    }
    Heroes * GetHeroes( const int id )
    {
        return ( id > 0 && id <= (int)heroes.size() ) ? &heroes[id - 1] : nullptr;
    }
    Heroes * GetHeroes( const fheroes2::Point & p )
    {
        auto it = heroAt.find( p.y * width + p.x );
        return it == heroAt.end() ? nullptr : &heroes[it->second - 1];
    }
    const MapEvent * GetMapEvent( const fheroes2::Point & )
    {
        static MapEvent e;
        return &e;
    }
    const Castle * getCastleEntrance( const fheroes2::Point & ) const
    {
        static Castle c;
        return &c;
    }

    int32_t width{ 0 };
    int32_t height{ 0 };
    std::vector<Maps::Tile> tiles;
    std::vector<Heroes> heroes;
    std::map<int32_t, int> heroAt;
};

extern World world;

namespace Maps
{
    inline uint32_t getNewObjectUID()
    {
        static uint32_t uid = 0x7F000000;
        return ++uid;
    }
}
