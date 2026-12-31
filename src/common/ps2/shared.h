#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>

#include "common/ps2/picture.h"

// The parts that every vehicle may have (rims, tires, exhausts, brakes, riders, decals, license plates), which the
// game keeps in page files and lists in a catalog. Only those that a mod changes or adds are made the Xbox's, into
// page files of their own beside the disc's, with a list of where each goes. The game puts the two lists together:
// src/game/more_parts.cpp.
namespace ps2 {

// The files of pages, by the number that the game knows each by: resources/vehicle/<name>.
struct PageFile {
    const wchar_t* name;
    uint32_t number;
    uint32_t room;  // for one of its pages in the Xbox version
};
constexpr PageFile kPageFiles[] = {{L"decal", 1, 0x10800},    {L"exhaust", 2, 0x2800}, {L"tire", 3, 0x14800},
                                   {L"brake", 4, 0x3000},     {L"rim", 5, 0x1D800},    {L"rider", 6, 0x20800},
                                   {L"shared_tex", 7, 0x5000}};
constexpr PageFile kGarageDecals = {L"decal_g", 1, 0x40800};  // in the place of the first, in the garage
constexpr const wchar_t* kMore = L"_more.xbpf";               // of a page file of ours, after its name
constexpr uint32_t kMoreNumber = 16;                          // added to the number of those it goes with

// The catalogs: decal and decal_g. The lists of ours are beside them.
constexpr const wchar_t *kList = L"decal.more", *kGarageList = L"decal_g.more";
// An empty file that a list comes with, so that the game's file layer knows the name: both lists in one are written
// over it.
constexpr const wchar_t *kBoth = L"decal_more.xbck", *kGarageBoth = L"decal_g_more.xbck";

// The tables of a catalog, by the word of its root that leads to each.
enum Table : uint32_t {
    kSecondDecals = 2,
    kDecals = 3,
    kFirstTextures = 4,  // and the next two: license plates by size
    kLastTextures = 6,
    kLetters = 7,
    kLargeLetters = 8,
    kSharedTextures = 9,
    kRims = 10,
    kTires = 11,  // pointers to a table for each kind of tire
    kBikeTires = 12,
    kBrakes = 13,
    kExhausts = 14,
    kSharedModels = 15,
    kRiders = 16,
};

struct MorePart {
    static constexpr uint32_t kBodySize = 0xA8;
    uint16_t table = 0, sub = 0;
    uint32_t index = 0;
    Place place;  // no page: the same as the first of the table, for one that could not be made the Xbox's
    uint16_t width = 0, height = 0;  // of a texture
    char name[32] = {};              // the same
    Place others[3];                 // of a rider: his bones
    uint8_t body[kBodySize] = {};    // the same: what his body is like
};
constexpr uint32_t kMorePartsMagic = 0x31524F4D;  // "MOR1", then how many, then each

struct SharedReport {
    uint32_t made = 0, failed = 0;
};
// `from`: a mod's resources/vehicle of the PS2 version. `to`: where the ones here go.
SharedReport ConvertShared(const std::filesystem::path& from, const std::filesystem::path& to);

// A number for each part of a catalog of the PS2 version, in the order of shared_originals.inc. For making that file.
void Fingerprints(const std::filesystem::path& from,
                  const std::function<void(uint32_t table, uint32_t sub, uint32_t index, uint32_t print)>& each);

}  // namespace ps2
