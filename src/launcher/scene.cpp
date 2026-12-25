#include "launcher/scene.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3dcompiler.h>
#include <imgui.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <future>

#include "core/log.h"
#include "launcher/window.h"

using Microsoft::WRL::ComPtr;

namespace launcher::scene {

namespace {

constexpr char kShader[] = R"(
cbuffer Frame : register(b0) { float2 size; float time; float travel; float2 look; float behind; float rush; float up; float3 rest; };

float4 Corner(uint i : SV_VertexID) : SV_Position {
    return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1);
}

float Hash(float n) { return frac(sin(n * 12.9898) * 43758.5453); }
float Hash2(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
float Noise(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Hash2(i), Hash2(i + float2(1, 0)), f.x), lerp(Hash2(i + float2(0, 1)), Hash2(i + 1), f.x), f.y);
}

static const float3 kHaze = float3(1.0, 0.36, 0.13);
static const float2 kVanish = float2(0.24, 0.035);  // where the avenue ends

// the buildings on both sides, from the far row to the near one. p.y is above the horizon
float3 City(float2 p, float soft) {
    float3 sky = lerp(float3(0.060, 0.022, 0.026), float3(0.007, 0.006, 0.010), saturate(p.y * 2.6));
    float3 c = sky + kHaze * 0.16 * exp(-p.y * 7) * exp(-p.x * p.x * 3.0);
    for (int row = 0; row < 4; row++) {
        float near = row / 3.0;
        float wide = lerp(0.045, 0.16, near);
        float x = p.x + look.x * lerp(0.004, 0.03, near);
        float at = x / wide + row * 17.3, id = floor(at), f = frac(at);
        float tall = lerp(0.10, 0.17, near) + Hash(id + row * 71) * lerp(0.15, 0.30, near);
        // the avenue stays open: buildings keep to the sides, the near ones further out
        float aside = abs((id + 0.5 - row * 17.3) * wide);
        tall *= smoothstep(lerp(0.0, 0.20, near), lerp(0.10, 0.55, near), aside) * 0.9 + 0.1 * (1 - near);
        float edge = smoothstep(0, 0.03 + soft, f) * smoothstep(0, 0.03 + soft, 1 - f);
        float wall = smoothstep(tall + 0.002 + soft * 0.03, tall, p.y) * edge;
        float3 body = lerp(float3(0.040, 0.026, 0.024), float3(0.006, 0.007, 0.010), near);
        float2 grid = float2(lerp(7, 13, near), lerp(130, 74, near));
        float2 cell = floor(float2(f * grid.x, p.y * grid.y)), g = frac(float2(f * grid.x, p.y * grid.y));
        float lit = step(0.60, Hash2(cell + id * 13.7 + row * 5)) * step(0.35, Hash2(float2(cell.y, id * 3.1 + row)));
        lit *= smoothstep(0.08, 0.26, g.x) * smoothstep(0.92, 0.74, g.x) * smoothstep(0.12, 0.34, g.y) * smoothstep(0.92, 0.70, g.y);
        float tone = Hash2(cell * 1.7 + id);
        float3 glass = tone > 0.86 ? float3(0.45, 0.72, 1.0) : lerp(float3(1.0, 0.58, 0.22), float3(1.0, 0.82, 0.55), tone);
        body += glass * lit * lerp(0.20, 0.42, near) * (0.35 + 0.65 * Hash2(cell + 3.3));
        // a red line along some roofs, as over the game's own title
        float roof = step(0.72, Hash(id * 5.3 + row)) * smoothstep(0.006, 0.0, abs(p.y - tall + 0.006));
        body += float3(1.0, 0.10, 0.05) * roof * 0.9;
        c = lerp(c, body + kHaze * 0.05 * exp(-p.y * 9) * (1 - near), wall);
        // and green ones down a few corners, as in the game's streets
        float tube = step(0.80, Hash(id * 9.1 + row * 3)) * smoothstep(0.022, 0.008, abs(f - 0.07)) * step(p.y, tall - 0.012);
        c += float3(0.22, 1.0, 0.20) * tube * edge * lerp(0.25, 0.65, near) * step(0.5, near);
        c += float3(1.0, 0.12, 0.05) * exp(-abs(p.y - tall) * 60) * step(0.72, Hash(id * 5.3 + row)) * 0.05 * edge * smoothstep(0.02, 0.06, tall);
    }
    return c;
}

// one lamp drawn out along the avenue: lane across it, height over it, all in metres
float Trail(float2 p, float lane, float height, float width, float speed, float seed) {
    float down = -(p.y) - 0.0015;
    float fall = 1.25 - height;
    float z = fall * 0.62 / max(sign(fall) * down, 1e-4);
    if (z < 0.6 || z > 260) return 0;
    float across = p.x * z / 0.62 - lane - z * z * 0.00006 * 14;
    float pixel = z / (0.62 * size.y) * 1.3;
    float w = max(width, pixel);
    float line_ = exp(-across * across / (w * w)) * width / w;
    float run = z * 0.035 + (travel * speed + seed * 9);
    float pulse = smoothstep(0.42, 0.75, Noise(float2(run, seed * 31)));
    return line_ * pulse * exp(-z * 0.010) * smoothstep(0.6, 2.5, z);
}

float3 Traffic(float2 p, float width, float mirror) {
    float3 c = 0;
    for (int i = 0; i < 14; i++) {
        bool away = i < 8;
        float seed = Hash(i * 3.7 + 1);
        float lane = away ? 1.0 + (i / 2) * 1.65 : -2.4 - (i - 8) / 2 * 1.9;
        lane += (i & 1 ? 0.62 : -0.62) + seed * 0.25;
        float height = (away ? 0.72 : 0.60) + 0.12 * Hash(i / 2 + 40);
        float light = Trail(p, lane, height * mirror, width, away ? -0.55 - 0.2 * Hash(i / 2) : 0.8 + 0.3 * Hash(i / 2), floor(i / 2) + 1);
        c += light * (away ? float3(1.0, 0.10, 0.045) : float3(1.0, 0.80, 0.50));
    }
    return c;
}

float4 Night(float4 pos : SV_Position) : SV_Target {
    float2 uv = (pos.xy - 0.5 * size) / size.y;
    uv -= look * 0.006;
    float2 p = float2(uv.x - kVanish.x, kVanish.y - uv.y);
    float3 c;
    if (p.y > 0) {
        c = City(p, 0);
    } else {
        float d = -p.y, z = 1.25 * 0.62 / max(d, 0.002), x = p.x * z / 0.62;
        float wet = Noise(float2(x * 0.7, z * 0.35)) * 0.6 + Noise(float2(x * 2.3, z * 1.1)) * 0.4;
        float rough = (Noise(float2(x * 6, z * 2.5)) - 0.5) * 0.030 * smoothstep(0, 0.2, d);
        // what stands behind, upside down and drawn out as water does
        float3 seen = 0;
        for (int i = 0; i < 5; i++) seen += City(float2(p.x + rough, d * (0.55 + i * 0.22) + 0.002), 0.10);
        c = float3(0.010, 0.010, 0.012) + seen / 5 * lerp(0.35, 1.15, wet) * exp(-d * 2.2);
        c += Traffic(float2(p.x + rough * 1.5, p.y), 0.17, -1) * lerp(0.10, 0.45, wet);
        float dash = smoothstep(0.05, 0.02, abs(frac((x + 0.2) / 3.3) - 0.5) * 3.3) * step(0.5, frac(z * 0.09 + travel * 0.4));
        c += 0.045 * dash * exp(-z * 0.05);
        // the double yellow line in the middle of the avenue
        float line_ = max(z * 1.3 / (0.62 * size.y), 0.055);
        float middle = exp(-pow((abs(x + 0.9) - 0.14) / line_, 2)) * 0.055 / line_;
        c += float3(1.0, 0.62, 0.10) * middle * (0.20 + 0.18 * wet) * exp(-z * 0.03);
        c += kHaze * 0.10 * exp(-d * 16) * exp(-p.x * p.x * 4);
    }
    c += Traffic(p, 0.055, 1) * (1.5 + rush * 1.5);
    c += Traffic(p, 0.30, 1) * 0.10;
    c += kHaze * (0.13 + rush * 0.25) * exp(-dot(p * float2(1.6, 5), p * float2(1.6, 5)) * 6);
    // darker to the left, where the words are, and all over behind a page
    c *= lerp(1, 0.30 + 0.70 * smoothstep(-0.85, 0.15, uv.x), 0.8);
    c *= lerp(1, 0.20, behind);
    c *= 1 - 0.55 * dot(uv * float2(0.75, 1.1), uv * float2(0.75, 1.1));
    // the dark red squares of the game's menus, behind a page
    float2 at = pos.xy / (size.y / 34);
    float2 square = floor(at), inside = frac(at);
    float dice = Hash2(square), glow = 0.5 + 0.5 * sin(time * (0.35 + dice) + dice * 40);
    float side = pow(saturate(abs(uv.x) * size.y / size.x * 2), 2.2) + 0.7 * pow(saturate(-uv.y * 2), 5);
    float tile = step(dice, 0.15 + side * 0.75) * step(0.05, inside.x) * step(0.05, inside.y);
    c += float3(0.26, 0.012, 0.014) * tile * side * (0.25 + 0.75 * glow * dice) * behind;
    c = 1 - exp(-c * 1.5);
    c = pow(max(c, 0), 0.85) * up;
    c += (Hash2(pos.xy + frac(time) * 61) - 0.5) / 160;  // against bands in the dark
    return float4(c, 1);
}
)";

struct Constants {
    float width, height, time, travel;
    float look_x, look_y, behind, rush;
    float up, rest[3];
};

struct Code {
    ComPtr<ID3DBlob> corner, night;
};

struct State {
    std::future<Code> code;
    ComPtr<ID3D11VertexShader> corner;
    ComPtr<ID3D11PixelShader> night;
    ComPtr<ID3D11Buffer> constants;
    Constants c{};
};
State g;

ComPtr<ID3DBlob> Compile(const char* entry, const char* profile) {
    ComPtr<ID3DBlob> code, errors;
    D3DCompile(kShader, sizeof(kShader) - 1, "scene", nullptr, nullptr, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3,
               0, &code, &errors);
    if (!code) LOGR("launcher: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no shader");
    return code;
}

bool Ready() {
    if (g.night) return true;
    if (!g.code.valid() || g.code.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    Code code = g.code.get();
    if (!code.corner || !code.night) return false;
    ID3D11Device* device = window::Device();
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = sizeof(Constants);
    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    device->CreateBuffer(&desc, nullptr, &g.constants);
    device->CreateVertexShader(code.corner->GetBufferPointer(), code.corner->GetBufferSize(), nullptr, &g.corner);
    device->CreatePixelShader(code.night->GetBufferPointer(), code.night->GetBufferSize(), nullptr, &g.night);
    return g.constants && g.corner && g.night;
}

}  // namespace

void Start() {
    g.code =
        std::async(std::launch::async, [] { return Code{Compile("Corner", "vs_5_0"), Compile("Night", "ps_5_0")}; });
}

void Draw(float width, float height, float behind, float rush) {
    if (!Ready()) return;
    const ImGuiIO& io = ImGui::GetIO();
    float step = std::min(io.DeltaTime, 0.05f);
    Constants& c = g.c;
    c.width = width;
    c.height = height;
    c.time += step;
    c.travel += step * (0.35f + rush * 5);
    // it leans a little after the pointer
    bool inside = io.MousePos.x >= 0 && io.MousePos.x < width && io.MousePos.y >= 0 && io.MousePos.y < height;
    c.look_x += ((inside ? io.MousePos.x / width * 2 - 1 : 0) - c.look_x) * std::min(step * 3, 1.0f);
    c.look_y += ((inside ? io.MousePos.y / height * 2 - 1 : 0) - c.look_y) * std::min(step * 3, 1.0f);
    c.behind = behind;
    c.rush = rush;
    c.up = std::min(c.up + step * 1.6f, 1.0f);
    ID3D11DeviceContext* context = window::Context();
    context->UpdateSubresource(g.constants.Get(), 0, nullptr, &c, 0, 0);
    D3D11_VIEWPORT view{0, 0, width, height, 0, 1};
    context->RSSetViewports(1, &view);
    context->RSSetState(nullptr);
    context->OMSetBlendState(nullptr, nullptr, ~0u);
    context->OMSetDepthStencilState(nullptr, 0);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(g.corner.Get(), nullptr, 0);
    context->PSSetShader(g.night.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, g.constants.GetAddressOf());
    context->Draw(3, 0);
}

void Stop() { g = State{}; }

}  // namespace launcher::scene
