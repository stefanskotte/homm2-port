#pragma once
/* Stub for the reference harness: just what maps_tiles.h/.cpp need from Heroes. */
#include <cstdint>
#include <string>

#include "color.h"
#include "mp2.h"

class Heroes
{
public:
    enum : int32_t
    {
        UNKNOWN = 0,
        JARKONAS = 70,
        HEROES_COUNT = 200
    };

    static bool isValidId( const int32_t heroId )
    {
        return heroId > UNKNOWN && heroId < HEROES_COUNT;
    }

    int GetID() const
    {
        return _id;
    }
    MP2::MapObjectType getObjectTypeUnderHero() const
    {
        return _objectTypeUnderHero;
    }
    void setObjectTypeUnderHero( const MP2::MapObjectType objectType )
    {
        _objectTypeUnderHero = ( ( objectType != MP2::OBJ_HERO ) ? objectType : MP2::OBJ_NONE );
    }
    PlayerColor GetColor() const
    {
        return PlayerColor::NONE;
    }
    bool isFriends( PlayerColor ) const
    {
        return false;
    }
    std::string String() const
    {
        return {};
    }

    int _id{ UNKNOWN };
    MP2::MapObjectType _objectTypeUnderHero{ MP2::OBJ_NONE };
};
