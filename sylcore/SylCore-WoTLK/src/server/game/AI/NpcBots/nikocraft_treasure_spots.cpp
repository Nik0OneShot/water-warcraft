/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Treasure - where minichests and chests can go: every place you can walk to.
 *
 * Asked for by a file beside the worldserver (nikocraft_treasure_pick.txt - tools/treasure/treasure.py pick writes
 * it), run once while the world loads (before the server opens: one thread, nothing else on the maps), the file
 * removed after. For every continent and every dungeon and raid it loads the ground (maps, vmaps, mmaps), samples
 * the navmesh's walkable surface for candidate spots, and writes one candidate per small cell with what
 * tools/treasure/treasure.py weighs: nikocraft_treasure_spots.txt. The script picks from those - no server restart
 * to tune.
 *
 * Can a player get there? The navmesh is the creatures' map - steeper slopes and higher steps than a player manages
 * - so it only suggests a route. The judge is a player's walk along it against the world's own collision (the maps
 * and vmaps the client collides with): from a place players surely stand (a road, a flight master, a graveyard, an
 * NPC you talk to, an instance's way in and its bosses), in 1-yard steps, never climbing more than a player can
 * walk up (1.2 yards a yard - about 50 degrees), nothing solid in the way at waist or head height, swimming allowed
 * (and out of the water up the same climb), dropping down allowed. Each walked route becomes a start for the next
 * ones. A spot no such walk reaches is written as one a player can't get to.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_treasure.h"
#include "DatabaseEnv.h"
#include "Field.h"
#include "QueryResult.h"
#include "DBCStores.h"
#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"
#include "DisableMgr.h"
#include "GameGraveyard.h"
#include "GameObject.h"
#include "GridTerrainData.h"
#include "IVMapMgr.h"
#include "Log.h"
#include "MMapFactory.h"
#include "MMapMgr.h"
#include "Map.h"
#include "MapMgr.h"
#include "ObjectMgr.h"
#include "Timer.h"
#include "VMapFactory.h"
#include "VMapMgr2.h"
#include "World.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <queue>
#include <random>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    constexpr char const* ASK_FILE = "nikocraft_treasure_pick.txt";
    constexpr char const* OUT_FILE = "nikocraft_treasure_spots.txt";
    constexpr uint32 CONTINENTS[] = { 0, 1, 530, 571 };

    struct Pt
    {
        float x, y, z;
    };

    // points by 64-yard buckets: the nearest one, quickly
    class Buckets
    {
    public:
        void Add(float x, float y, float z) { _cells[Key(x, y)].push_back({ x, y, z }); }
        bool Empty() const { return _cells.empty(); }

        float Nearest(float x, float y, float cap) const
        {
            float best = cap;
            int const r = int(std::ceil(cap / SIZE));
            int const cx = int(std::floor(x / SIZE)), cy = int(std::floor(y / SIZE));
            for (int dx = -r; dx <= r; ++dx)
                for (int dy = -r; dy <= r; ++dy)
                {
                    auto const it = _cells.find(Pack(cx + dx, cy + dy));
                    if (it == _cells.end())
                        continue;
                    for (Pt const& p : it->second)
                        best = std::min(best, std::hypot(p.x - x, p.y - y));
                }
            return best;
        }

    private:
        static constexpr float SIZE = 64.f;
        static int64 Pack(int x, int y) { return (int64(x) << 32) ^ uint32(y); }
        static int64 Key(float x, float y) { return Pack(int(std::floor(x / SIZE)), int(std::floor(y / SIZE))); }
        std::unordered_map<int64, std::vector<Pt>> _cells;
    };

    struct MapInfo
    {
        uint32 id = 0;
        bool continent = false;
        bool raid = false;
        uint32 spawnMask = 1, maxPlayers = 0;
        std::string name;
        std::vector<Pt> creatures, roads, entrances;
        std::vector<Pt> anchors;                        // places players surely stand: the walks start there
        std::vector<std::pair<Pt, uint32>> chests;      // existing treasure chests (and their spawn id)
    };

    // points by 64-yard buckets: the nearest few (the walks' starts)
    class PointIndex
    {
    public:
        void Add(Pt const& p) { _cells[Key(p.x, p.y)].push_back(p); ++_count; }
        size_t Size() const { return _count; }

        std::vector<Pt> Nearest(float x, float y, float z, size_t k, float cap) const
        {
            std::vector<std::pair<float, Pt>> found;
            int const cx = int(std::floor(x / SIZE)), cy = int(std::floor(y / SIZE));
            int const most = int(std::ceil(cap / SIZE));
            for (int r = 0; r <= most; ++r)
            {
                for (int dx = -r; dx <= r; ++dx)
                    for (int dy = -r; dy <= r; ++dy)
                    {
                        if (std::max(std::abs(dx), std::abs(dy)) != r)
                            continue;
                        auto const it = _cells.find(Pack(cx + dx, cy + dy));
                        if (it == _cells.end())
                            continue;
                        for (Pt const& p : it->second)
                        {
                            float const d = std::sqrt((p.x - x) * (p.x - x) + (p.y - y) * (p.y - y) + 0.25f * (p.z - z) * (p.z - z));
                            if (d <= cap)
                                found.emplace_back(d, p);
                        }
                    }
                if (found.size() >= k * 3 && r >= 1)
                    break;
            }
            std::sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
            std::vector<Pt> out;
            for (auto const& [d, p] : found)
            {
                out.push_back(p);
                if (out.size() >= k)
                    break;
            }
            return out;
        }

    private:
        static constexpr float SIZE = 64.f;
        static int64 Pack(int x, int y) { return (int64(x) << 32) ^ uint32(y); }
        static int64 Key(float x, float y) { return Pack(int(std::floor(x / SIZE)), int(std::floor(y / SIZE))); }
        std::unordered_map<int64, std::vector<Pt>> _cells;
        size_t _count = 0;
    };

    // a player's walk along the navmesh's route from `from` to `to` against the world's collision: true if it gets
    // there (the points walked, every 8 yards, into `walked`)
    constexpr float STEP = 0.5f;                        // yards a step
    constexpr float CLIMB = 1.0f;                       // most a player rises a yard: 45 degrees (a player manages about 50)
    constexpr float SLOPE = 1.0f;                       // the ground it stands on no steeper than 45 degrees, any way (steeper: it slides)
    constexpr float WAIST = 1.0f, HEAD = 1.8f;          // nothing solid in the way at these heights

    // how steep the ground is at a point (rise a yard, the steepest way): from the floor half a yard each way round it
    // (a side missing - a ledge's edge, a wall - is left out: the other side, or the point itself, stands in)
    float GroundSlope(Map* map, float x, float y, float z)
    {
        constexpr float D = 0.6f;
        auto const at = [&](float px, float py) {
            float const h = map->GetHeight(PHASEMASK_NORMAL, px, py, z + 1.2f, true, 3.f);
            return h > INVALID_HEIGHT && std::fabs(h - z) <= 1.5f ? h : INVALID_HEIGHT;
        };
        auto const axis = [&](float hp, float hm) {
            if (hp > INVALID_HEIGHT && hm > INVALID_HEIGHT)
                return (hp - hm) / (2.f * D);
            if (hp > INVALID_HEIGHT)
                return (hp - z) / D;
            if (hm > INVALID_HEIGHT)
                return (z - hm) / D;
            return 0.f;
        };
        float const gx = axis(at(x + D, y), at(x - D, y)), gy = axis(at(x, y + D), at(x, y - D));
        return std::sqrt(gx * gx + gy * gy);
    }

    // why a walk failed: N no polygon near a start or the spot, P no whole route, S no straight route, G nothing to stand
    // on (a cliff face), L lava or slime, C too steep a climb, K ground too steep to stand on, W something in the way at
    // the waist, H at the head, E it ended off the spot, T too long
    char Walk(Map* map, VMAP::IVMapMgr* vmaps, dtNavMeshQuery* q, dtQueryFilter const& filter, Pt const& from, Pt const& to,
        std::vector<Pt>& walked, float navZ)
    {
        float const extents[3] = { 3.f, 6.f, 3.f };
        // the spot's polygon where the navmesh has it: a spot under water is on the bottom, its polygon on the surface
        float const a[3] = { from.y, from.z, from.x }, b[3] = { to.y, navZ, to.x };
        dtPolyRef startRef = 0, endRef = 0;
        float startPt[3], endPt[3];
        if (dtStatusFailed(q->findNearestPoly(a, extents, &filter, &startRef, startPt)) || !startRef ||
            dtStatusFailed(q->findNearestPoly(b, extents, &filter, &endRef, endPt)) || !endRef)
            return 'N';
        static dtPolyRef path[2048];
        int pathCount = 0;
        if (dtStatusFailed(q->findPath(startRef, endRef, startPt, endPt, &filter, path, &pathCount, 2048)) || !pathCount ||
            path[pathCount - 1] != endRef)
            return 'P';                                 // no whole route (or too long a one)
        static float straight[512 * 3];
        static unsigned char flags[512];
        static dtPolyRef refs[512];
        int count = 0;
        if (dtStatusFailed(q->findStraightPath(startPt, endPt, path, pathCount, straight, flags, refs, &count, 512)) || count < 1)
            return 'S';
        uint32 const phase = PHASEMASK_NORMAL;
        // the start: on the ground (or swimming) where it stands
        float px = from.x, py = from.y;
        float pz = map->GetHeight(phase, px, py, from.z + 2.f, true, 10.f);
        if (pz <= INVALID_HEIGHT)
            pz = from.z;
        float total = 0.f, sinceMark = 0.f;
        for (int i = 0; i < count; ++i)
        {
            float const tx = straight[i * 3 + 2], ty = straight[i * 3 + 0];
            float const len = std::hypot(tx - px, ty - py);
            int const steps = std::max(1, int(std::ceil(len / STEP)));
            float const sx = (tx - px) / float(steps), sy = (ty - py) / float(steps);
            float const stepLen = len / float(steps);
            for (int k = 0; k < steps; ++k)
            {
                float const nx = px + sx, ny = py + sy;
                float ground = map->GetHeight(phase, nx, ny, pz + 2.f, true, 80.f);
                if (ground <= INVALID_HEIGHT)
                    return 'G';                         // a cliff face, a wall of terrain: nothing to stand on
                float nz = ground;
                bool swimming = false;
                LiquidData const water = map->GetLiquidData(phase, nx, ny, ground, 2.f, MAP_ALL_LIQUIDS);
                if (water.Status != LIQUID_MAP_NO_WATER && water.Level > ground + 1.5f)
                {
                    if (water.Flags & (MAP_LIQUID_TYPE_MAGMA | MAP_LIQUID_TYPE_SLIME))
                        return 'L';                     // not through lava or slime
                    nz = water.Level;                   // swimming: at the surface
                    swimming = true;
                }
                float const rise = nz - pz;
                if (rise > CLIMB * stepLen + 0.05f)
                    return 'C';                         // too steep to walk up (no jumps: a jump the walk can't prove)
                if (!swimming && GroundSlope(map, nx, ny, nz) > SLOPE)
                    return 'K';                         // ground a player slides off
                // nothing solid in the way: at the waist and at the head
                if (!vmaps->isInLineOfSight(map->GetId(), px, py, pz + WAIST, nx, ny, nz + WAIST, VMAP::ModelIgnoreFlags::Nothing))
                    return 'W';
                if (!vmaps->isInLineOfSight(map->GetId(), px, py, pz + HEAD, nx, ny, nz + HEAD, VMAP::ModelIgnoreFlags::Nothing))
                    return 'H';
                px = nx;
                py = ny;
                pz = nz;
                total += stepLen;
                sinceMark += stepLen;
                if (sinceMark >= 8.f)
                {
                    walked.push_back({ px, py, pz });
                    sinceMark = 0.f;
                }
                if (total > 1500.f)
                    return 'T';
            }
        }
        // there: where it ends is the spot (the route ends on the spot's polygon, beside it) - or straight above it at the
        // water's surface (a dive down)
        if (std::hypot(px - to.x, py - to.y) > 2.5f)
            return 'E';
        if (std::fabs(pz - to.z) <= 3.f)
            return GroundSlope(map, to.x, to.y, to.z) > SLOPE ? 'K' : '+';     // (and the spot itself ground to stand on)
        LiquidData const water = map->GetLiquidData(phase, to.x, to.y, to.z, 2.f, MAP_ALL_LIQUIDS);
        return water.Status != LIQUID_MAP_NO_WATER && water.Level > to.z && std::fabs(pz - water.Level) <= 2.f ? '+' : 'E';
    }

    float Hypot3(Pt const& a, Pt const& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }

    bool IsTreasureChest(GameObjectTemplate const* t)
    {
        if (!t || t->type != GAMEOBJECT_TYPE_CHEST)
            return false;
        return t->name.find("Chest") != std::string::npos || t->name.find("Footlocker") != std::string::npos ||
            t->name.find("Strongbox") != std::string::npos;
    }

    // the mmap tiles a map has (mmaps/MMMXXYY.mmtile): the grids to load
    std::vector<std::pair<int, int>> Tiles(uint32 mapId)
    {
        std::vector<std::pair<int, int>> out;
        std::filesystem::path const dir = std::filesystem::path(sWorld->GetDataPath()) / "mmaps";
        std::error_code ec;
        std::string const prefix = Acore::StringFormat("{:03}", mapId);
        for (auto const& e : std::filesystem::directory_iterator(dir, ec))
        {
            std::string const n = e.path().filename().string();
            if (n.size() != 14 || n.compare(0, 3, prefix) != 0 || n.compare(7, 7, ".mmtile") != 0)
                continue;
            out.emplace_back(std::atoi(n.substr(3, 2).c_str()), std::atoi(n.substr(5, 2).c_str()));
        }
        return out;
    }

    void PickMap(MapInfo const& info, std::ofstream& out, std::mt19937& rng)
    {
        uint32 const started = getMSTime();
        Map* map = sMapMgr->CreateBaseMap(info.id);
        if (!map || !DisableMgr::IsPathfindingEnabled(map))
            return;
        MMAP::MMapMgr* mmaps = MMAP::MMapFactory::createOrGetMMapMgr();
        VMAP::IVMapMgr* vmaps = VMAP::VMapFactory::createOrGetVMapMgr();

        // the ground: every grid with a navmesh tile
        std::vector<std::pair<int, int>> const tiles = Tiles(info.id);
        std::vector<GridCoord> made;
        for (auto const& [gx, gy] : tiles)
        {
            GridCoord const g(gx, gy);
            if (map->IsGridCreated(g))
                continue;
            map->GetGridTerrainData(g);
            made.push_back(g);
        }
        dtNavMesh const* mesh = mmaps->GetNavMesh(info.id);
        dtNavMeshQuery const* query = mmaps->GetNavMeshQuery(info.id, 0);
        if (!mesh || !query)
            return;

        // where you can walk: the navmesh joined to the roads, the creatures, the way in
        dtQueryFilter filter;
        filter.setIncludeFlags(NAV_GROUND | NAV_WATER | NAV_MAGMA | NAV_SLIME);
        filter.setExcludeFlags(0);
        std::unordered_set<dtPolyRef> reachable;
        std::queue<dtPolyRef> open;
        auto const seed = [&](Pt const& p) {
            float const center[3] = { p.y, p.z, p.x };
            float const extents[3] = { 6.f, 12.f, 6.f };
            dtPolyRef ref = 0;
            float nearest[3];
            if (dtStatusSucceed(query->findNearestPoly(center, extents, &filter, &ref, nearest)) && ref && reachable.insert(ref).second)
                open.push(ref);
        };
        for (Pt const& p : info.roads)
            seed(p);
        for (Pt const& p : info.entrances)
            seed(p);
        size_t const stride = std::max<size_t>(1, info.creatures.size() / 4000);
        for (size_t i = 0; i < info.creatures.size(); i += stride)
            seed(info.creatures[i]);
        while (!open.empty())
        {
            dtPolyRef const ref = open.front();
            open.pop();
            dtMeshTile const* tile = nullptr;
            dtPoly const* poly = nullptr;
            mesh->getTileAndPolyByRefUnsafe(ref, &tile, &poly);
            if (!tile || !poly)
                continue;
            for (unsigned int l = poly->firstLink; l != DT_NULL_LINK; l = tile->links[l].next)
            {
                dtPolyRef const next = tile->links[l].ref;
                if (next && reachable.insert(next).second)
                    open.push(next);
            }
        }

        Buckets roads, mobs, ways;
        for (Pt const& p : info.roads)
            roads.Add(p.x, p.y, p.z);
        for (Pt const& p : info.creatures)
            mobs.Add(p.x, p.y, p.z);
        for (Pt const& p : info.entrances)
            ways.Add(p.x, p.y, p.z);

        // the zones: their creatures and their level (the level cap's levels, as loaded)
        std::map<uint32, std::pair<uint32, uint32>> zoneStats;   // zone -> creatures, level sum
        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
        {
            if (data.mapid != info.id)
                continue;
            CreatureTemplate const* t = sObjectMgr->GetCreatureTemplate(data.id1);
            if (!t)
                continue;
            uint32 const zone = map->GetZoneId(PHASEMASK_NORMAL, data.posX, data.posY, data.posZ);
            auto& s = zoneStats[zone];
            ++s.first;
            s.second += (uint32(t->minlevel) + uint32(t->maxlevel)) / 2;
        }
        for (auto const& [zone, s] : zoneStats)
        {
            AreaTableEntry const* area = sAreaTableStore.LookupEntry(zone);
            out << "zone\t" << info.id << '\t' << zone << '\t' << s.first << '\t' << (s.first ? s.second / s.first : 0) << '\t'
                << (area ? area->area_name[0] : "?") << '\n';
        }
        for (auto const& [p, spawnId] : info.chests)
            out << "chest\t" << info.id << '\t' << map->GetZoneId(PHASEMASK_NORMAL, p.x, p.y, p.z) << '\t' << spawnId << '\n';

        // the samples: points on the walkable surface, area-weighted, one kept a cell
        float const cell = info.continent ? 50.f : 20.f;
        uint32 const perTile = info.continent ? 300 : 900;
        float const probe = info.continent ? 30.f : 12.f;
        std::uniform_real_distribution<float> unit(0.f, 1.f);
        std::unordered_map<int64, Pt> kept;
        uint32 samples = 0;
        for (int i = 0; i < mesh->getMaxTiles(); ++i)
        {
            dtMeshTile const* tile = mesh->getTile(i);
            if (!tile || !tile->header || !tile->dataSize)
                continue;
            dtPolyRef const base = mesh->getPolyRefBase(tile);
            std::vector<std::pair<float, int>> weights;     // cumulative area, poly
            float total = 0.f;
            for (int p = 0; p < tile->header->polyCount; ++p)
            {
                dtPoly const& poly = tile->polys[p];
                if (poly.getType() != DT_POLYTYPE_GROUND || !(poly.flags & (NAV_GROUND | NAV_WATER)) || !reachable.count(base | dtPolyRef(p)))
                    continue;
                float area = 0.f;
                float const* a = &tile->verts[poly.verts[0] * 3];
                for (int v = 2; v < poly.vertCount; ++v)
                {
                    float const* b = &tile->verts[poly.verts[v - 1] * 3];
                    float const* c = &tile->verts[poly.verts[v] * 3];
                    area += std::fabs((b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])) * 0.5f;
                }
                if (area <= 0.f)
                    continue;
                total += area;
                weights.emplace_back(total, p);
            }
            if (weights.empty())
                continue;
            for (uint32 n = 0; n < perTile; ++n)
            {
                float const pick = unit(rng) * total;
                auto const it = std::lower_bound(weights.begin(), weights.end(), std::make_pair(pick, 0));
                dtPoly const& poly = tile->polys[(it == weights.end() ? weights.back() : *it).second];
                // a point in the polygon: a triangle of its fan, a point in that
                int const tri = 1 + int(unit(rng) * float(poly.vertCount - 2)) % std::max(1, poly.vertCount - 2);
                float const* a = &tile->verts[poly.verts[0] * 3];
                float const* b = &tile->verts[poly.verts[tri] * 3];
                float const* c = &tile->verts[poly.verts[std::min(tri + 1, poly.vertCount - 1)] * 3];
                float u = unit(rng), v = unit(rng);
                if (u + v > 1.f)
                {
                    u = 1.f - u;
                    v = 1.f - v;
                }
                // recast's (x, y, z) are the world's (y, z, x)
                Pt const pt = { a[2] + u * (b[2] - a[2]) + v * (c[2] - a[2]), a[0] + u * (b[0] - a[0]) + v * (c[0] - a[0]),
                    a[1] + u * (b[1] - a[1]) + v * (c[1] - a[1]) };
                ++samples;
                int64 const key = (int64(int(std::floor(pt.x / cell))) << 32) ^ uint32(int(std::floor(pt.y / cell)));
                if (!kept.count(key))
                    kept[key] = pt;
                else if (unit(rng) < 0.3f)
                    kept[key] = pt;                         // a different one some of the time: not always the first
            }
        }

        // a player's walks: from the anchors outward, the nearest candidates first (each walk a start for the next)
        dtNavMeshQuery* walkQuery = dtAllocNavMeshQuery();
        bool const canWalk = walkQuery && dtStatusSucceed(walkQuery->init(mesh, 65535));
        PointIndex starts;
        for (Pt const& p : info.anchors)
        {
            float const z = map->GetHeight(PHASEMASK_NORMAL, p.x, p.y, p.z + 2.f, true, 10.f);
            starts.Add({ p.x, p.y, z > INVALID_HEIGHT ? z : p.z });
        }
        std::vector<Pt> order;
        order.reserve(kept.size());
        for (auto const& [key, pt] : kept)
            order.push_back(pt);
        Buckets anchorDist;
        for (Pt const& p : info.anchors)
            anchorDist.Add(p.x, p.y, p.z);
        std::vector<std::pair<float, size_t>> byDistance;
        for (size_t i = 0; i < order.size(); ++i)
            byDistance.emplace_back(anchorDist.Empty() ? 0.f : anchorDist.Nearest(order[i].x, order[i].y, 5000.f), i);
        std::sort(byDistance.begin(), byDistance.end());
        uint32 walkedOk = 0, walkedTried = 0;

        // what the script weighs, for each kept one
        uint32 written = 0;
        for (auto const& [dist0, index] : byDistance)
        {
            Pt const pt = order[index];
            float x = pt.x, y = pt.y, z = pt.z;
            float ground = map->GetHeight(PHASEMASK_NORMAL, x, y, z + 2.f, true, 40.f);
            if (ground <= INVALID_HEIGHT || z - ground > 30.f)
                continue;
            if (std::fabs(ground - z) > 6.f)
            {
                // a water poly (the surface): the bottom below it
                LiquidData const water = map->GetLiquidData(PHASEMASK_NORMAL, x, y, ground, 2.f, MAP_ALL_LIQUIDS);
                if (water.Status == LIQUID_MAP_NO_WATER)
                    continue;
            }
            z = ground;
            LiquidData const water = map->GetLiquidData(PHASEMASK_NORMAL, x, y, z, 2.f, MAP_ALL_LIQUIDS);
            float depth = 0.f;
            if (water.Status != LIQUID_MAP_NO_WATER && water.Level > z)
            {
                if (water.Flags & (MAP_LIQUID_TYPE_MAGMA | MAP_LIQUID_TYPE_SLIME))
                    continue;                               // never in lava or slime
                depth = water.Level - z;
                if (depth > 20.f)
                    continue;                               // a dive, not an expedition
            }
            uint32 zone = 0, area = 0;
            map->GetZoneAndAreaId(PHASEMASK_NORMAL, zone, area, x, y, z);
            bool const covered = !vmaps->isInLineOfSight(info.id, x, y, z + 2.f, x, y, z + 45.f, VMAP::ModelIgnoreFlags::Nothing);
            float sum = 0.f;
            int n = 0;
            for (int d = 0; d < 8; ++d)
            {
                float const a = float(d) * float(M_PI) / 4.f;
                float const h = map->GetHeight(PHASEMASK_NORMAL, x + probe * std::cos(a), y + probe * std::sin(a), z + probe, true, probe * 3.f);
                if (h > INVALID_HEIGHT)
                {
                    sum += h;
                    ++n;
                }
            }
            float const elev = n ? z - sum / float(n) : 0.f;
            // room for it: nothing solid just above (a slab, a beam - inside geometry), and how many of eight ways around
            // are open at a chest's height (against a wall: five or so; inside one: none)
            bool const headroom = vmaps->isInLineOfSight(info.id, x, y, z + 0.3f, x, y, z + 2.2f, VMAP::ModelIgnoreFlags::Nothing);
            int open = 0;
            // ... and what of it is a thing standing beside it (hides a minichest): ways closed by something solid (a
            // wall, a rock, a trunk - the vmaps: models only), ways closed by a steep bank (the terrain more than 1.5
            // yards higher 1.5 yards off - not a gentle hillside, which closed a way above too)
            int walls = 0, banks = 0;
            for (int d = 0; d < 8; ++d)
            {
                float const a = float(d) * float(M_PI) / 4.f;
                float const ox = x + 1.5f * std::cos(a), oy = y + 1.5f * std::sin(a);
                if (!vmaps->isInLineOfSight(info.id, x, y, z + 0.8f, ox, oy, z + 0.8f, VMAP::ModelIgnoreFlags::Nothing))
                {
                    ++walls;
                    continue;
                }
                float const terrain = map->GetGridHeight(ox, oy);
                if (terrain > INVALID_HEIGHT && terrain > z + 1.5f)
                    ++banks;
                float const h = map->GetHeight(PHASEMASK_NORMAL, ox, oy, z + 2.f, false, 10.f);   // the terrain: not into a hillside
                if (h <= INVALID_HEIGHT || h < z + 0.8f)
                    ++open;
            }
            // can a player get there: a walk from the nearest places players are (or have been walked to)
            bool reached = false;
            std::string why, route = "-";
            if (canWalk && headroom && open >= 5)
            {
                ++walkedTried;
                for (Pt const& from : starts.Nearest(x, y, z, 5, 700.f))
                {
                    std::vector<Pt> walked;
                    char const result = Walk(map, vmaps, walkQuery, filter, from, { x, y, z }, walked, pt.z);
                    why += result;
                    if (result == '+')
                    {
                        reached = true;
                        for (Pt const& w : walked)
                            starts.Add(w);
                        starts.Add({ x, y, z });
                        // the walk's last stretch (its start, then a point every 8 yards; up to 12): where the real
                        // client's walk to it starts (reachtest)
                        std::vector<Pt> way{ from };
                        way.insert(way.end(), walked.begin(), walked.end());
                        size_t const first = way.size() > 12 ? way.size() - 12 : 0;
                        route.clear();
                        for (size_t i = first; i < way.size(); ++i)
                            route += Acore::StringFormat("{}{:.2f},{:.2f},{:.2f}", route.empty() ? "" : ";", way[i].x, way[i].y, way[i].z);
                        break;
                    }
                }
                walkedOk += reached;
            }
            float const terrain = map->GetGridHeight(x, y);
            float const aboveTerrain = terrain > INVALID_HEIGHT && terrain > -400.f ? z - terrain : -999.f;
            float const road = roads.Empty() ? -1.f : roads.Nearest(x, y, 600.f);
            float const mob = mobs.Empty() ? 200.f : mobs.Nearest(x, y, 200.f);
            float const way = ways.Empty() ? -1.f : ways.Nearest(x, y, 2000.f);
            out << "c\t" << info.id << '\t' << zone << '\t' << area << '\t' << Acore::StringFormat("{:.2f}\t{:.2f}\t{:.2f}", x, y, z) << '\t'
                << Acore::StringFormat("{:.0f}\t{:.0f}\t{}\t{:.1f}\t{:.1f}\t{:.0f}\t{}\t{}\t{}\t{:.1f}\t{}\t{}\t{}\t{}", road, mob, covered ? 1 : 0, elev, depth,
                    way, headroom ? 1 : 0, open, reached ? 1 : 0, aboveTerrain, why.empty() ? "-" : why, route, walls, banks) << '\n';
            ++written;
        }
        if (walkQuery)
            dtFreeNavMeshQuery(walkQuery);
        LOG_INFO("server.loading", "NikoCraft treasure spots: map {} ({}) - {} tiles, {} candidates, a player walks to {} of {} tried ({} "
            "places players are), {} ms", info.id, info.name, tiles.size(), written, walkedOk, walkedTried, info.anchors.size(), GetMSTimeDiffToNow(started));

        // the ground stays loaded (Map keeps its grids to itself): the run that picks is followed by a restart
    }
}

namespace NikoCraftTreasure
{
    void PickSpotsIfAsked()
    {
        std::error_code ec;
        if (!std::filesystem::exists(ASK_FILE, ec))
            return;
        uint32 const started = getMSTime();
        LOG_INFO("server.loading", "NikoCraft treasure spots: picking places for minichests and chests everywhere ({} asked for it)", ASK_FILE);

        // the maps: the continents, and every dungeon and raid with creatures in it
        std::map<uint32, MapInfo> maps;
        for (uint32 id : CONTINENTS)
        {
            maps[id].id = id;
            maps[id].continent = true;
        }
        std::map<uint32, uint32> creatureCount;
        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
            ++creatureCount[data.mapid];
        for (uint32 i = 0; i < sMapStore.GetNumRows(); ++i)
        {
            MapEntry const* m = sMapStore.LookupEntry(i);
            if (!m || !m->IsDungeon() || !creatureCount[m->MapID])     // a raid may hold one creature (Onyxia's Lair); treasure.py keeps real instances
                continue;
            MapInfo& info = maps[m->MapID];
            info.id = m->MapID;
            info.raid = m->IsRaid();
            info.maxPlayers = m->maxPlayers;
            info.spawnMask = 0;
            for (uint8 d = 0; d < MAX_DIFFICULTY; ++d)
                if (GetMapDifficultyData(m->MapID, Difficulty(d)))
                    info.spawnMask |= 1 << d;
            if (!info.spawnMask)
                info.spawnMask = 1;
        }
        for (auto& [id, info] : maps)
            if (MapEntry const* m = sMapStore.LookupEntry(id))
                info.name = m->name[0];
        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
        {
            auto const it = maps.find(data.mapid);
            if (it != maps.end())
                it->second.creatures.push_back({ data.posX, data.posY, data.posZ });
        }
        for (auto const& [spawnId, data] : sObjectMgr->GetAllGOData())
        {
            auto const it = maps.find(data.mapid);
            if (it == maps.end() || spawnId >= 5600000)
                continue;
            if (IsTreasureChest(sObjectMgr->GetGameObjectTemplate(data.id)))
                it->second.chests.push_back({ { data.posX, data.posY, data.posZ }, uint32(spawnId) });
        }
        // places players surely stand: NPCs you talk to (not triggers, not fliers), an instance's bosses, flight masters,
        // graveyards (and the roads and ways in, below)
        uint32 const talk = UNIT_NPC_FLAG_GOSSIP | UNIT_NPC_FLAG_QUESTGIVER | UNIT_NPC_FLAG_TRAINER | UNIT_NPC_FLAG_VENDOR_MASK |
            UNIT_NPC_FLAG_REPAIR | UNIT_NPC_FLAG_FLIGHTMASTER | UNIT_NPC_FLAG_SPIRITHEALER | UNIT_NPC_FLAG_INNKEEPER | UNIT_NPC_FLAG_BANKER;
        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
        {
            auto const it = maps.find(data.mapid);
            CreatureTemplate const* t = sObjectMgr->GetCreatureTemplate(data.id1);
            if (it == maps.end() || !t || (t->flags_extra & CREATURE_FLAG_EXTRA_TRIGGER) || !t->Movement.IsGroundAllowed())
                continue;
            bool const boss = !it->second.continent && (t->rank == 3 || (t->flags_extra & CREATURE_FLAG_EXTRA_DUNGEON_BOSS));
            if ((t->npcflag & talk) || boss)
                it->second.anchors.push_back({ data.posX, data.posY, data.posZ });
        }
        for (uint32 i = 0; i < sTaxiNodesStore.GetNumRows(); ++i)
            if (TaxiNodesEntry const* n = sTaxiNodesStore.LookupEntry(i))
            {
                auto const it = maps.find(n->map_id);
                if (it != maps.end())
                    it->second.anchors.push_back({ n->x, n->y, n->z });
            }
        for (auto const& [id, g] : sGraveyard->GetGraveyardData())
        {
            auto const it = maps.find(g.Map);
            if (it != maps.end())
                it->second.anchors.push_back({ g.x, g.y, g.z });
        }
        if (QueryResult r = WorldDatabase.Query("SELECT `mapid`, `x`, `y`, `z` FROM `creature_template_npcbot_wander_nodes`"))
            do
            {
                Field* f = r->Fetch();
                auto const it = maps.find(f[0].Get<uint32>());
                if (it != maps.end())
                {
                    it->second.roads.push_back({ f[1].Get<float>(), f[2].Get<float>(), f[3].Get<float>() });
                    it->second.anchors.push_back(it->second.roads.back());
                }
            } while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT `target_map`, `target_position_x`, `target_position_y`, `target_position_z` FROM `areatrigger_teleport`"))
            do
            {
                Field* f = r->Fetch();
                auto const it = maps.find(f[0].Get<uint32>());
                if (it != maps.end())
                {
                    it->second.anchors.push_back({ f[1].Get<float>(), f[2].Get<float>(), f[3].Get<float>() });
                    if (!it->second.continent)
                        it->second.entrances.push_back(it->second.anchors.back());
                }
            } while (r->NextRow());

        std::ofstream out(OUT_FILE, std::ios::trunc);
        out << "# NikoCraft treasure spot candidates (sylcore nikocraft_treasure_spots.cpp) - read by tools/treasure/treasure.py spots\n"
            << "# map <id> <continent|dungeon|raid> <spawnMask> <maxPlayers> <name>\n"
            << "# zone <map> <zone> <creatures> <avg level> <name>\n"
            << "# chest <map> <zone> <spawn id>   (a treasure chest there already)\n"
            << "# c <map> <zone> <area> <x> <y> <z> <road yd, -1 none> <creature yd> <covered> <elevation> <water depth> <way in yd, -1 none>"
               " <headroom 0/1> <open ways of 8> <a player walks there 0/1> <above the terrain yd, -999 none> <the walks' letters>"
               " <the walk's last stretch: x,y,z;x,y,z... (its start, then every 8 yards), - none> <ways of 8 closed by something"
               " solid (vmaps)> <ways of 8 closed by a steep bank (terrain 1.5+ yd higher)>\n";
        for (auto const& [id, info] : maps)
            out << "map\t" << id << '\t' << (info.continent ? "continent" : info.raid ? "raid" : "dungeon") << '\t' << info.spawnMask << '\t'
                << info.maxPlayers << '\t' << info.name << '\n';
        std::mt19937 rng(20261130);
        for (auto const& [id, info] : maps)
            PickMap(info, out, rng);
        out.close();
        std::filesystem::remove(ASK_FILE, ec);
        LOG_INFO("server.loading", "NikoCraft treasure spots: {} maps done in {} s -> {}", maps.size(), GetMSTimeDiffToNow(started) / 1000, OUT_FILE);
    }
}
