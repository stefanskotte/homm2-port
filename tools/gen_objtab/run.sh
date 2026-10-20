#!/bin/bash
# Build the fheroes2 reference tool (h2ref) from the fheroes2 sources and regenerate src/game/objtab.c.
#   tools/gen_objtab/run.sh            regenerate src/game/objtab.c
#   tools/gen_objtab/run.sh MAPFILE    also dump fheroes2's passability for MAPFILE (see h2ref.cpp)
# Needs a C++17 compiler and the fheroes2 checkout in ref/fheroes2 (only at generation time).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
fh=${FHEROES2:-$root/ref/fheroes2/src}
src=$fh/fheroes2
b=${BUILD:-${TMPDIR:-/tmp}/h2ref-build}
CXX=${CXX:-c++}
mkdir -p "$b/inc"

# Headers used unchanged, copied so that their siblings (heroes.h, world.h...) are not picked up.
cp "$src/heroes/direction.h" "$src/world/world_regions.h" "$src/kingdom/race.h" "$b/inc/"

# Enumerations from heavy headers, wrapped in minimal classes.
enumblock() { awk -v start="$2" 'index($0, start) { on = 1 } on { print } on && /^    };/ { exit }' "$1"; }
{ echo '#pragma once'; echo '#include <cstdint>'; echo 'class Artifact { public:'
  enumblock "$src/resource/artifact.h" "enum : int32_t"; echo '};'; } > "$b/inc/artifact.h"
{ echo '#pragma once'; echo '#include <cstdint>'; echo 'class Monster { public:'
  enumblock "$src/monster/monster.h" "enum MonsterType : int32_t"; echo '};'; } > "$b/inc/monster.h"
{ echo '#pragma once'; echo 'namespace Resource {'
  awk '/^namespace Resource/ { ns = 1 } ns && /^    enum$/ { on = 1 } on { print } on && /^    };/ { exit }' "$src/resource/resource.h"
  echo '}'; } > "$b/inc/resource.h"

# Functions copied verbatim out of maps_tiles.cpp, maps.cpp and direction.cpp.
ex() { awk -v sigs="$2" -f "$here/extract.awk" "$1"; }
{
    echo '#include <algorithm>'
    echo '#include <bitset>'
    echo '#include <cassert>'
    echo '#include <set>'
    echo '#include "icn.h"'
    echo '#include "logging.h"'
    echo '#include "map_object_info.h"'
    echo '#include "maps.h"'
    echo '#include "maps_tiles.h"'
    echo '#include "tools.h"'
    echo '#include "race.h"'
    echo '#include "world.h"'
    echo 'namespace {'
    ex "$src/maps/maps_tiles.cpp" "bool isValidShadowSprite(|bool isReefs(|bool isValidReefsSprite(|bool isShortObject(|bool isDetachedObjectType(|bool isCombinedObject(|bool updatePriceOfLoyaltyObjectType(|bool isObjectPartShadow("
    ex "$src/world/world_pathfinding.cpp" "bool isMovementAllowedForColor("
    echo '}'
    echo 'bool h2ref_isShortObject( MP2::MapObjectType t ) { return isShortObject( t ); }'
    echo 'bool h2ref_isDetachedObjectType( MP2::MapObjectType t ) { return isDetachedObjectType( t ); }'
    echo 'bool h2ref_isCombinedObject( MP2::MapObjectType t ) { return isCombinedObject( t ); }'
    echo 'bool h2ref_isMovementAllowed( int from, int dir ) { return isMovementAllowedForColor( from, dir, PlayerColor::NONE, false, false ); }'
    echo 'bool h2ref_isObjectPartShadow( const Maps::ObjectPart & p ) { return isObjectPartShadow( p ); }'
    ex "$src/maps/maps_tiles.cpp" "void Maps::Tile::Init(|void Maps::Tile::setBoat(|fheroes2::Point Maps::Tile::GetCenter(|Heroes * Maps::Tile::getHero(|void Maps::Tile::setHero(|MP2::MapObjectType Maps::Tile::_getMainObjectTypeUnderHero(|void Maps::Tile::setMainObjectType(|int32_t Maps::Tile::getTileIndependentPassability(|void Maps::Tile::setInitialPassability(|void Maps::Tile::updatePassability(|bool Maps::Tile::doesObjectExist(|bool Maps::Tile::isSpriteRoad(|void Maps::Tile::pushGroundObjectPart(|void Maps::Tile::sortObjectParts(|Maps::ObjectPart * Maps::Tile::getGroundObjectPart(|Maps::ObjectPart * Maps::Tile::getTopObjectPart(|bool Maps::Tile::isSuitableForDisembarkation(|bool Maps::Tile::isSuitableForSummoningBoat(|bool Maps::Tile::isPassabilityTransparent(|bool Maps::Tile::isPassableFrom(|bool Maps::Tile::isShadow(|void Maps::Tile::fixMP2MapTileObjectType(|bool Maps::Tile::removeObjectPartsByUID(|void Maps::Tile::replaceObject(|void Maps::Tile::updateObjectImageIndex(|void Maps::Tile::updateObjectType(|uint32_t Maps::Tile::getObjectIdByObjectIcnType(|std::vector<MP2::ObjectIcnType> Maps::Tile::getValidObjectIcnTypes(|bool Maps::Tile::containsAnyObjectIcnType(|bool Maps::Tile::isAnyTallObjectOnTile(|int32_t Maps::Tile::getIndexOfMainTile(|bool Maps::Tile::isDetachedObject(|bool Maps::Tile::isStream("
    ex "$src/maps/maps.cpp" "int32_t Maps::GetDirectionIndex(|bool Maps::isValidDirection(|bool Maps::isValidAbsIndex(|int32_t Maps::GetIndexFromAbsPoint( const int32_t x|fheroes2::Point Maps::GetPoint(|Maps::Indexes Maps::getAroundIndexes( const int32_t tileIndex, const int32_t maxDistanceFromTile|Maps::Indexes Maps::getAroundIndexes( const int32_t tileIndex, const int32_t width|void Maps::ReplaceRandomCastleObjectId(|void Maps::UpdateCastleSprite("
    echo 'namespace Maps {'
    echo 'bool removeObjectFromTileByType( const Tile & tile, const MP2::MapObjectType objectType );'
    echo 'bool removeObjectFromMapByUID( const int32_t startTileIndex, const uint32_t objectUID );'
    ex "$src/maps/maps_tiles_helper.cpp" "void removeMainObjectFromTile(|bool removeObjectFromTileByType(|bool removeObjectFromMapByUID("
    echo '}'
    ex "$src/heroes/direction.cpp" "int Direction::Reflect(|bool Direction::isDiagonal("
} > "$b/extracted.cpp"

# The real mp2.cpp and map_object_info.cpp, plus the harness.
inc="-I$here/stubs -I$b/inc -I$src/maps -I$fh/engine -I$src/agg -I$src/kingdom -I$here"
$CXX -std=c++17 -O1 -DNDEBUG -w $inc -o "$b/h2ref" \
    "$here/h2ref.cpp" "$b/extracted.cpp" "$src/maps/map_object_info.cpp" "$src/maps/mp2.cpp"

"$b/h2ref" tables > "$root/src/game/objtab.c"
echo "wrote src/game/objtab.c"
if [ $# -ge 1 ]; then "$b/h2ref" pass "$@"; fi
