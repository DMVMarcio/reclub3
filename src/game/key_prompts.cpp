// The game's prompts, with keys in place of the controller's buttons while the player uses the keyboard, or those of the
// controller there is. Most of the latter are pictures that game/button_pictures.cpp redraws; what a picture alone cannot
// change is here for both. The game has them in four forms:
// - signs of its fonts, and names in words, in its texts;
// - small pictures, in its Flash movies (the menus) and in the HUD;
// - in the movie of the map, a disc of the button's colour and a letter over it, or a letter in a drawn frame;
// - pictures of a whole message, the box of the HUD that asks for the Back button.
#include "game/key_prompts.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <iterator>
#include <string>
#include <string_view>

#include "game/key_textures.h"
#include "gpu/shaders.h"
#include "input/active_device.h"
#include "input/controls.h"
#include "input/pad_signs.h"
#include "menu/button_words.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// the prompts name what a PlayStation controller has
bool Symbols() { return !active_device::Keyboard() && pad_signs::PlayStation(); }
// their pictures are drawn anew
bool Buttons() { return !active_device::Keyboard() && (pad_signs::g_sharp || pad_signs::PlayStation()); }

constexpr size_t A = controls::Index("a"), B = controls::Index("b"), X = controls::Index("x"), Y = controls::Index("y"),
                 White = controls::Index("white"), Black = controls::Index("black"), Back = controls::Index("back"),
                 LeftTrigger = controls::Index("left_trigger"), RightTrigger = controls::Index("right_trigger"),
                 None = controls::kCount;

// pictures of a button alone, by the hash of their first level's bytes. Those of the HUD are kept upside down
struct ButtonPicture {
    uint64_t hash;
    size_t control;
    bool upside_down = false;
};
constexpr ButtonPicture kButtons[] = {
    {0xE3D77E5B3C6FD859, A},       {0x7CCB46FC01FCD977, A},           {0x58638FCC0EB2DB1B, B},
    {0xACF6C66CD62747F9, B},       {0x505606F7703D0D2F, X},           {0x1BB47048218D81A5, X},
    {0x74CAD309C3C18434, Y},       {0x058D101E6B8262E4, Y},           {0x60CCDF7452271D33, White},
    {0x248CEDE65D94D048, Black},   {0xA5C4DDFBB9BD4360, LeftTrigger}, {0xE30F20CE490EC0B9, RightTrigger},
    {0x9FD79B2ABC6E62CB, A, true}, {0xF35B5F83F4CA47E3, B, true},     {0x6A6E962CE0B87CF7, Y, true},
};
constexpr uint64_t kDisc = 0x51E45C56B09D5E06;  // the map's

// A vertex the movies give: x, y, z, colour, u, v
constexpr size_t kMovieVertex = 6, kColor = 3, kCorners = 4;

// what the letters being written stand for
struct Letters {
    bool active = false;
    size_t control = None;  // the first letter becomes its key, the others go
    float x = 0, y = 0;     // of the key's middle from the letter's
    float w = 0, h = 0;
};
Letters g_letters;
bool g_after_disc = false;  // the next letter belongs to the disc just drawn
int g_leave_out = 0;        // of the shapes that follow, the button drawn beside the word BACK

uint32_t g_replaced = 0;  // the texture the game had for this draw

float& Number(uint32_t& word) { return reinterpret_cast<float&>(word); }

bool Use(gpu::State& state, uint32_t texture) {
    if (!texture) return false;
    g_replaced = std::exchange(state.textures[0], texture);
    return true;
}

// the four corners around a middle, with the whole texture between them
void PlaceKey(std::vector<uint32_t>& vertices, float x, float y, float w, float h) {
    float middle_x = 0, middle_y = 0;
    for (size_t i = 0; i < kCorners; i++) {
        middle_x += Number(vertices[i * kMovieVertex]) / kCorners;
        middle_y += Number(vertices[i * kMovieVertex + 1]) / kCorners;
    }
    for (size_t i = 0; i < kCorners; i++) {
        uint32_t* v = &vertices[i * kMovieVertex];
        bool right = Number(v[0]) > middle_x, low = Number(v[1]) > middle_y;
        Number(v[0]) = middle_x + x + (right ? w : -w) / 2;
        Number(v[1]) = middle_y + y + (low ? h : -h) / 2;
        v[kColor] |= 0xFFFFFF;  // only how clear it is stays
        Number(v[4]) = right ? 1.0f : 0.0f;
        Number(v[5]) = low ? 1.0f : 0.0f;
    }
}

// other discs of the map stand under its pictures
size_t OfDisc(uint32_t color) {
    switch (color & 0xFFFFFF) {
        case 0x90BC00:
            return A;
        case 0xF89880:
            return B;
        case 0x0064CC:
            return X;
        default:
            return None;
    }
}

// a movie's draw, by its vertices; false leaves it out
bool DrawMovie(gpu::State& state, std::vector<uint32_t>& vertices) {
    bool one = vertices.size() == kCorners * kMovieVertex;
    if (g_letters.active) {
        if (g_letters.control == None || !one || !state.textures[0]) return false;
        size_t control = std::exchange(g_letters.control, None);
        if (Use(state, key_textures::Cap(control)))
            PlaceKey(vertices, g_letters.x, g_letters.y, g_letters.w, g_letters.h);
        return true;
    }
    if (g_leave_out > 0) {
        g_leave_out--;
        if (!state.textures[0]) return false;
        g_leave_out = 0;
    }
    return true;
}

bool IsSmall(const gpu::TextureDesc& d) {
    constexpr uint32_t kDxt1 = 0x0C, kDxt5 = 0x0F;
    return (d.format == kDxt1 || d.format == kDxt5) && !d.cube &&
           ((d.width == d.height && (d.width == 32 || d.width == 16)) || (d.width == 128 && d.height == 64));
}

constexpr size_t kLongest = 512;  // of a text, with its end

// for one text at a time, but some are measured while others are drawn: the next call gets another one
uint32_t Lend(const std::u16string& text) {
    constexpr uint32_t kCount = 16;
    static const uint32_t buffers = mem::AllocSystem(kCount * kLongest * 2);
    static std::atomic<uint32_t> next = 0;
    if (!buffers || text.size() >= kLongest) return 0;
    uint32_t at = buffers + next++ % kCount * uint32_t(kLongest) * 2;
    std::copy_n(text.c_str(), text.size() + 1, static_cast<char16_t*>(HostPtr(at)));
    return at;
}

// of the open movie, by the number its texts have for it
uint32_t MovieFont(uint32_t number) { return R32(R32(R32(0x501418) + 0x10) + number * 4); }

// a movie's fonts have only the letters it was made with
bool HasBrackets(uint32_t font) {
    constexpr uint32_t kAscii = 0x18;  // the letter's number, 0 for one it lacks
    return G<uint8_t>(font + kAscii + '[') && G<uint8_t>(font + kAscii + ']');
}

uint32_t g_field_font = 0;  // of the changing text being drawn

// a movie's fixed text is a list of commands, words of 16 bits
constexpr uint32_t kCommands = 0x20;
bool Says(uint32_t text, std::string_view word) {
    enum { End, Font, Color, Across, Down, Glyphs };
    uint32_t at = R32(text + kCommands), font = 0;
    auto next = [&] { return G<uint16_t>(std::exchange(at, at + 2)); };
    while (uint32_t command = next()) {
        if (command == Font) {
            font = MovieFont(next());
            next();
        } else if (command == Color) {
            at += 4;
        } else if (command == Across || command == Down) {
            at += 2;
        } else if (command == Glyphs) {
            if (!font || next() != word.size()) return false;
            uint32_t codes = R32(font + 0x10);
            for (char c : word) {
                if (G<uint16_t>(codes + next() * 2u) != uint16_t(c)) return false;
                next();  // to the next letter
            }
            return !next();
        } else {
            return false;
        }
    }
    return false;
}

}  // namespace

namespace key_prompts {

bool Draw(gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride) {
    [[maybe_unused]] static const bool reserved = [] {
        key_textures::Reserve(std::array{A, B, X, Y, White, Black, Back, LeftTrigger, RightTrigger});
        return true;
    }();
    const bool keys = active_device::Keyboard();
    if (!keys && !Buttons()) return true;
    if (vertices && stride == kMovieVertex * 4 && !DrawMovie(state, *vertices)) return false;
    gpu::TextureDesc d;
    // everything the prompts are drawn with is fixed function, bit 0 marks the city's and the cars' programs
    if (g_replaced || state.vs_handle & 1 || !state.textures[0] || !gpu::Describe(state.textures[0], d) || !IsSmall(d))
        return true;
    uint64_t hash = gpu::Hash(HostPtr(d.data), gpu::LevelSize(d, 0));
    if (hash == kDisc && vertices && vertices->size() == kCorners * kMovieVertex) {
        constexpr float kLarger = 1.1f;
        std::vector<uint32_t>& v = *vertices;
        size_t control = OfDisc(v[kColor]);
        if (control == None || !Use(state, key_textures::Cap(control))) return true;
        float low_x = Number(v[0]), high_x = low_x, low_y = Number(v[1]), high_y = low_y;
        for (size_t i = 1; i < kCorners; i++) {
            low_x = std::min(low_x, Number(v[i * kMovieVertex])),
            high_x = std::max(high_x, Number(v[i * kMovieVertex]));
            low_y = std::min(low_y, Number(v[i * kMovieVertex + 1]));
            high_y = std::max(high_y, Number(v[i * kMovieVertex + 1]));
        }
        PlaceKey(v, 0, 0, (high_x - low_x) * kLarger, (high_y - low_y) * kLarger);
        g_after_disc = true;
        return true;
    }
    if (key_textures::IsMessageBox(hash)) {
        if (!keys && !Symbols()) return true;
        Use(state, key_textures::MessageBox(d, hash));
        return true;
    }
    auto button = std::find_if(std::begin(kButtons), std::end(kButtons), [&](const auto& b) { return b.hash == hash; });
    // the renderer has the controller's for the others
    if (button == std::end(kButtons) || (!keys && !button->upside_down) || (button->upside_down && !vertices))
        return true;
    if (Use(state, key_textures::Cap(button->control)) && button->upside_down)
        for (size_t v = stride / 4 - 1; v < vertices->size(); v += stride / 4)
            Number((*vertices)[v]) = 1 - Number((*vertices)[v]);
    return true;
}

void Drawn(gpu::State& state) {
    if (g_replaced) state.textures[0] = std::exchange(g_replaced, 0);
}

}  // namespace key_prompts

// Every text of the game, measured or drawn: thiscall(x, y, text, scale x, scale y, layout, draw, out) on the font
X86_EXTERN_FUNC(__imp__sub_000EAE40);
X86_FUNC(sub_000EAE40) {
    uint32_t text = ctx.esp + 12;
    if (bool keys = active_device::Keyboard(); R32(text) && (keys || Symbols())) {
        const auto* from = static_cast<const char16_t*>(HostPtr(R32(text)));
        std::u16string_view was(from, std::char_traits<char16_t>::length(from));
        std::u16string now = keys ? button_words::WithKeys(was) : button_words::WithNames(was);
        if (uint32_t lent = now.empty() ? 0 : Lend(now)) W32(text, lent);
    }
    __imp__sub_000EAE40(ctx, base);
}

// A movie's fixed text: thiscall(what places it on the screen, its movie). BACK, in the garage, has the button over it
X86_EXTERN_FUNC(__imp__sub_00066F60);
X86_FUNC(sub_00066F60) {
    bool back = (active_device::Keyboard() || Symbols()) && Says(ctx.ecx, "BACK") && key_textures::Cap(Back);
    if (back) g_letters = {true, Back, 12, -8, 24, 23};
    __imp__sub_00066F60(ctx, base);
    if (!back) return;
    g_letters = {};
    g_leave_out = 2;
}

// A movie's changing text: the same call. On the map single letters are the buttons
X86_EXTERN_FUNC(__imp__sub_00067310);
X86_FUNC(sub_00067310) {
    constexpr uint32_t kText = 8, kFont = 0x18;
    std::string_view text;
    if (uint32_t at = R32(ctx.ecx + kText); at && (active_device::Keyboard() || Buttons()))
        text = static_cast<const char*>(HostPtr(at));
    bool disc = text.size() == 1 && std::exchange(g_after_disc, false);
    size_t trigger = text == "L" ? size_t(LeftTrigger) : text == "r" ? size_t(RightTrigger) : None;
    if (disc)
        g_letters = {true};
    else if (trigger != None && key_textures::Cap(trigger))
        g_letters = {true, trigger, 0.5f, -1.7f, 23, 23};
    if (active_device::Keyboard() || Symbols()) g_field_font = MovieFont(G<uint16_t>(ctx.ecx + kFont));
    __imp__sub_00067310(ctx, base);
    g_field_font = 0;
    g_letters = {};
}

// What the game put into such a text, as UTF-8: thiscall(buffer, its size) on the movie's string, returns the buffer
X86_EXTERN_FUNC(__imp__sub_00063D40);
X86_FUNC(sub_00063D40) {
    uint32_t size = R32(ctx.esp + 8);
    __imp__sub_00063D40(ctx, base);
    if (!g_field_font || !ctx.eax) return;
    auto* text = static_cast<char*>(HostPtr(ctx.eax));
    std::string now = active_device::Keyboard() ? button_words::WithKeys(text, HasBrackets(g_field_font))
                                                : button_words::WithNames(std::string_view(text));
    if (!now.empty() && now.size() < size) std::copy_n(now.c_str(), now.size() + 1, text);
}
