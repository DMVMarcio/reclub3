// The player's own songs, in place of the console's soundtracks. The game knew how to play the discs that an owner had
// copied to the console: it lists them with the console's library, offers each beside its kinds of music, and plays a
// song through the console's decoder. Here the list is the music library's and the decoder reads the player's files.
#include "game/player_songs.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "common/music/song_notice.h"
#include "common/music/song_stream.h"
#include "common/music/song_tags.h"
#include "common/paths.h"
#include "core/log.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kNone = 0xFFFFFFFF;

// XSOUNDTRACK_DATA
constexpr uint32_t kId = 0, kSongs = 4, kLength = 8, kName = 12;
constexpr size_t kNameChars = 32;

// what XFindFirstSoundtrack gives, closed by the same function as a search for saves, which only frees one so marked
constexpr uint32_t kAllocate = 0x182E7, kFindTag = 0x24830000;  // stdcall(bytes, tag)
constexpr uint32_t kFindMark = 0x4E49434B, kFindBytes = 0x10, kFindAt = 4;

// the decoder's object, XACT's only way to a song
constexpr uint32_t kDecoderBytes = 0x94, kDecoderTag = 0x6482A000;
constexpr uint32_t kConstruct = 0x426003;  // thiscall()
constexpr uint32_t kChannels = 0x10, kPcmBytes = 0x20, kNotItsFile = 0x3C, kState = 0x40;
constexpr uint32_t kReferences = 0x84;
constexpr uint32_t kCanDecode = 4;           // of kState
constexpr uint32_t kEndless = 0x7FFF0000;    // the length is known only at the end, where less comes than was asked for
constexpr uint32_t kFrameBytes = 4;          // two channels of 16 bits
constexpr uint32_t kSongMs = 3 * 60 * 1000;  // asked for with the names, never used
constexpr uint32_t kOutOfMemory = 0x8007000E;  // E_OUTOFMEMORY

// XMEDIAPACKET
constexpr uint32_t kBuffer = 0, kBytes = 4, kCompleted = 8, kStatus = 12;

// an open song, until the decoder takes it
struct SongObject : Object {
    explicit SongObject(std::filesystem::path f) : Object(ObjType::Other), file(std::move(f)) {}
    std::filesystem::path file;
};

std::mutex g_lock;
std::unordered_map<uint32_t, std::shared_ptr<SongStream>> g_streams;  // by the decoder's address

std::shared_ptr<SongStream> StreamOf(uint32_t decoder) {
    std::lock_guard guard(g_lock);
    auto found = g_streams.find(decoder);
    return found == g_streams.end() ? nullptr : found->second;
}

void Describe(uint32_t data, uint32_t station) {
    const music_library::Playing& playing = player_songs::Stations()[station];
    std::memset(HostPtr(data), 0, kName + kNameChars * 2);
    W32(data + kId, station);
    W32(data + kSongs, uint32_t(playing.songs.size()));
    W32(data + kLength, uint32_t(playing.songs.size()) * kSongMs);
    const std::u16string name = song_notice::Station(playing.name);
    std::memcpy(HostPtr(data + kName), name.data(), std::min(name.size(), kNameChars - 1) * 2);
}

}  // namespace

namespace player_songs {

const std::vector<music_library::Playing>& Stations() {
    static const std::vector<music_library::Playing> stations = [] {
        music_library::Look();  // the player may have put more there since
        std::vector<music_library::Playing> all = music_library::ToPlay();
        size_t songs = 0;
        for (const music_library::Playing& station : all) {
            song_tags::ReadAhead(station.songs);
            songs += station.songs.size();
        }
        if (songs) LOGR("music: %zu songs of the player in %zu stations", songs, all.size());
        return all;
    }();
    return stations;
}

const std::filesystem::path* Song(uint32_t station, uint32_t index) {
    const std::vector<music_library::Playing>& all = Stations();
    return station < all.size() && index < all[station].songs.size() ? &all[station].songs[index] : nullptr;
}

}  // namespace player_songs

// XFindFirstSoundtrack, stdcall(XSOUNDTRACK_DATA*)
X86_FUNC(sub_00325046) {
    const uint32_t data = R32(ctx.esp + 4);
    uint32_t find = kNone;
    if (!player_songs::Stations().empty())
        if (const uint32_t made = CallGuest(ctx, kAllocate, {kFindBytes, kFindTag})) {
            find = made;
            W32(find, kFindMark);
            W32(find + kFindAt, 0);
            Describe(data, 0);
        }
    Return(ctx, find, 1);
}

// XFindNextSoundtrack, stdcall(search, XSOUNDTRACK_DATA*)
X86_FUNC(sub_00325027) {
    const uint32_t find = R32(ctx.esp + 4), at = R32(find + kFindAt) + 1;
    const bool more = at < player_songs::Stations().size();
    if (more) {
        W32(find + kFindAt, at);
        Describe(R32(ctx.esp + 8), at);
    }
    Return(ctx, more, 2);
}

// XGetSoundtrackSongInfo, stdcall(soundtrack, index, id*, length*, name, its characters); each of the last may be null
X86_FUNC(sub_003250FD) {
    const uint32_t station = R32(ctx.esp + 4), index = R32(ctx.esp + 8), id = R32(ctx.esp + 12),
                   length = R32(ctx.esp + 16), name = R32(ctx.esp + 20), chars = R32(ctx.esp + 24);
    const std::filesystem::path* song = player_songs::Song(station, index);
    if (!song) return Return(ctx, 0, 6);
    if (id) W32(id, station << 16 | index);
    if (length) W32(length, kSongMs);
    if (name && chars) player_songs::WriteNotice(name, chars, *song);
    Return(ctx, 1, 6);
}

void player_songs::WriteNotice(uint32_t to, uint32_t chars, const std::filesystem::path& song) {
    const std::u16string text = song_notice::Of(song);
    const size_t size = std::min<size_t>(text.size(), chars - 1);
    std::memcpy(HostPtr(to), text.data(), size * 2);
    W16(to + uint32_t(size) * 2, 0);
}

// XOpenSoundtrackSong, stdcall(song's id, asynchronous): a file, which the caller closes
X86_FUNC(sub_00325325) {
    const uint32_t id = R32(ctx.esp + 4);
    const std::filesystem::path* song = player_songs::Song(id >> 16, id & 0xFFFF);
    Return(ctx, song ? NewHandle(std::make_shared<SongObject>(*song)) : kNone, 2);
}

// a decoder for a file, stdcall({name, file, offset, bytes ahead}*, decoder**)
X86_EXTERN_FUNC(__imp__sub_004260AD);
X86_FUNC(sub_004260AD) {
    const uint32_t from = R32(ctx.esp + 4), out = R32(ctx.esp + 8);
    const auto song = std::dynamic_pointer_cast<SongObject>(FromHandle(R32(from + 4)));
    if (!song) return __imp__sub_004260AD(ctx, base);  // one of the disc's
    const uint32_t decoder = CallGuest(ctx, kAllocate, {kDecoderBytes, kDecoderTag});
    W32(out, decoder);
    if (!decoder) return Return(ctx, kOutOfMemory, 2);
    LOGI("music: plays %s", paths::Utf8(song->file.filename()).c_str());
    menus::ThisCall(ctx, kConstruct, decoder, {});
    W32(decoder + kChannels, 2);
    W32(decoder + kPcmBytes, kEndless);
    G<uint8_t>(decoder + kNotItsFile) = 1;
    {
        std::lock_guard guard(g_lock);
        g_streams[decoder] = std::make_shared<SongStream>(song->file);
    }
    Return(ctx, 0, 2);
}

// Release, stdcall(decoder)
X86_EXTERN_FUNC(__imp__sub_00426077);
X86_FUNC(sub_00426077) {
    const uint32_t decoder = R32(ctx.esp + 4);
    std::shared_ptr<SongStream> last;  // let go of without the lock
    if (R32(decoder + kReferences) == 1) {
        std::lock_guard guard(g_lock);
        if (auto found = g_streams.find(decoder); found != g_streams.end()) {
            last = std::move(found->second);
            g_streams.erase(found);
        }
    }
    __imp__sub_00426077(ctx, base);
}

// its work between two buffers, stdcall(decoder): reading ahead, here on the stream's own thread
X86_EXTERN_FUNC(__imp__sub_00425B8F);
X86_FUNC(sub_00425B8F) {
    const uint32_t decoder = R32(ctx.esp + 4);
    const auto stream = StreamOf(decoder);
    if (!stream) return __imp__sub_00425B8F(ctx, base);
    if (stream->Ready()) W32(decoder + kState, R32(decoder + kState) | kCanDecode);
    Return(ctx, 0, 1);
}

// Process, stdcall(decoder, in, out): sound into a packet of the output's. Less than its size ends the song
X86_EXTERN_FUNC(__imp__sub_00425F87);
X86_FUNC(sub_00425F87) {
    const uint32_t packet = R32(ctx.esp + 12);
    const auto stream = StreamOf(R32(ctx.esp + 4));
    if (!stream) return __imp__sub_00425F87(ctx, base);
    const uint32_t buffer = R32(packet + kBuffer), bytes = R32(packet + kBytes);
    const uint32_t got = uint32_t(stream->Read(&G<int16_t>(buffer), bytes / kFrameBytes)) * kFrameBytes;
    std::memset(HostPtr(buffer + got), 0, bytes - got);
    if (const uint32_t completed = R32(packet + kCompleted)) W32(completed, got);
    if (const uint32_t status = R32(packet + kStatus)) W32(status, 0);
    Return(ctx, 0, 3);
}

// Flush, stdcall(decoder): back to the song's beginning. XACT does it as it lets go of one, and nothing plays after it
X86_EXTERN_FUNC(__imp__sub_00425F23);
X86_FUNC(sub_00425F23) {
    if (!StreamOf(R32(ctx.esp + 4))) return __imp__sub_00425F23(ctx, base);
    Return(ctx, 0, 1);
}
