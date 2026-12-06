/* Present-time post-processing, through the live-draw engine's present hook:
 *
 *   guest surface --[FXAA]--> aa target --[final]--> back buffer --[overlay]
 *
 * final: fits the picture to the window for the chosen aspect (letterbox /
 * 16:10 fill / stretch), sharpens (contrast-adaptive), and applies the CRT
 * look (curvature, scanlines, aperture-grille mask, vignette). overlay: the
 * settings menu, drawn on the CPU by jj_menu_render into an upload buffer. */
#include "jj_port.h"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3dcompiler.lib")

#include "rsx_live_draw.h"

/* Guard of the sprite-clamp instruction patches (patches/insn_patches.json):
 * the game binds every sprite texture with WRAP addressing, and linear
 * filtering then bleeds the opposite edge into a sprite's outermost pixels
 * (a 1px dark line beside the title tray). Set before the guest starts. */
extern "C" int g_jj_sprite_clamp;
int g_jj_sprite_clamp = 0;

static const char* kShaders = R"HLSL(
cbuffer C : register(b0) {
    float4 srcSize;   // w, h, 1/w, 1/h of the texture sampled
    float4 uvRect;    // region of it shown: u0, v0, u1, v1
    float4 outSize;   // viewport w, h, 1/w, 1/h
    float4 p0;        // sharpen 0..1, crt on, scanlines 0..1, curvature 0..1
    float4 p1;        // mask 0..1, unused x3
};
Texture2D T0 : register(t0);
Texture2D T1 : register(t1);
SamplerState L : register(s0);
SamplerState P : register(s1);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

V vs(uint id : SV_VertexID) {
    V o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.uv = t;
    o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

float luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }

float4 ps_fxaa(V i) : SV_Target {
    float2 r = srcSize.zw, uv = i.uv;
    float3 nw = T0.SampleLevel(L, uv + float2(-1, -1) * r, 0).rgb;
    float3 ne = T0.SampleLevel(L, uv + float2( 1, -1) * r, 0).rgb;
    float3 sw = T0.SampleLevel(L, uv + float2(-1,  1) * r, 0).rgb;
    float3 se = T0.SampleLevel(L, uv + float2( 1,  1) * r, 0).rgb;
    float3 m  = T0.SampleLevel(L, uv, 0).rgb;
    float lnw = luma(nw), lne = luma(ne), lsw = luma(sw), lse = luma(se), lm = luma(m);
    float lmin = min(lm, min(min(lnw, lne), min(lsw, lse)));
    float lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));
    if (lmax - lmin < max(0.0312, lmax * 0.125)) return float4(m, 1);
    float2 dir = float2(-((lnw + lne) - (lsw + lse)), (lnw + lsw) - (lne + lse));
    float red = max((lnw + lne + lsw + lse) * (0.25 / 8.0), 1.0 / 128.0);
    float rmin = 1.0 / (min(abs(dir.x), abs(dir.y)) + red);
    dir = clamp(dir * rmin, -8.0, 8.0) * r;
    float3 a = 0.5 * (T0.SampleLevel(L, uv + dir * (1.0 / 3.0 - 0.5), 0).rgb +
                      T0.SampleLevel(L, uv + dir * (2.0 / 3.0 - 0.5), 0).rgb);
    float3 b = a * 0.5 + 0.25 * (T0.SampleLevel(L, uv - dir * 0.5, 0).rgb +
                                 T0.SampleLevel(L, uv + dir * 0.5, 0).rgb);
    float lb = luma(b);
    return float4((lb < lmin || lb > lmax) ? a : b, 1);
}

float4 ps_final(V i) : SV_Target {
    float2 uv = i.uv;
    bool crt = p0.y > 0.5;
    if (crt && p0.w > 0) {
        float2 c = uv * 2 - 1;
        c *= 1.0 + (c.yx * c.yx) * (p0.w * 0.12);
        uv = c * 0.5 + 0.5;
        if (any(uv < 0) || any(uv > 1)) return float4(0, 0, 0, 1);
    }
    float2 suv = lerp(uvRect.xy, uvRect.zw, uv);
    float3 c = T0.SampleLevel(L, suv, 0).rgb;
    if (p0.x > 0) {
        float2 d = srcSize.zw;
        float3 n = T0.SampleLevel(L, suv + float2(0, -d.y), 0).rgb;
        float3 s = T0.SampleLevel(L, suv + float2(0,  d.y), 0).rgb;
        float3 e = T0.SampleLevel(L, suv + float2( d.x, 0), 0).rgb;
        float3 w = T0.SampleLevel(L, suv + float2(-d.x, 0), 0).rgb;
        float3 mn = min(c, min(min(n, s), min(e, w)));
        float3 mx = max(c, max(max(n, s), max(e, w)));
        float3 amp = sqrt(saturate(min(mn, 1.0 - mx) / max(mx, 1e-4)));
        float3 wt = amp * (-1.0 / lerp(8.0, 4.0, p0.x));
        c = saturate((c + (n + s + e + w) * wt) / (1.0 + 4.0 * wt));
    }
    if (crt) {
        float2 px = uv * outSize.xy;
        float period = max(2.0, floor(outSize.y / 360.0 + 0.5));
        float sl = sin(3.14159265 * frac(px.y / period));
        c *= 1.0 - p0.z * 0.55 * (1.0 - sl);
        c *= 1.0 + p0.z * 0.30;
        float k = fmod(floor(px.x), 3.0);
        float a = 1.0 - p1.x * 0.45;
        float3 mask = k < 0.5 ? float3(1, a, a) : (k < 1.5 ? float3(a, 1, a) : float3(a, a, 1));
        c *= mask * (1.0 + p1.x * 0.25);
        float2 v = uv * (1.0 - uv);
        c *= pow(saturate(v.x * v.y * 15.0), 0.18);
    }
    return float4(saturate(c), 1);
}

float4 ps_overlay(V i) : SV_Target {
    return T1.SampleLevel(P, i.uv, 0);
}
)HLSL";

struct Post {
    ID3D12Device* dev = nullptr;
    ID3D12RootSignature* rs = nullptr;
    ID3D12PipelineState *pso_fxaa = nullptr, *pso_final = nullptr, *pso_overlay = nullptr;
    ID3D12DescriptorHeap *srv = nullptr, *rtv = nullptr;
    UINT srv_step = 0, rtv_step = 0;
    ID3D12Resource* aa = nullptr; u32 aa_w = 0, aa_h = 0;
    D3D12_RESOURCE_STATES aa_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    ID3D12Resource *ov = nullptr, *ov_up = nullptr; uint8_t* ov_map = nullptr;
    u32 ov_w = 0, ov_h = 0, ov_pitch = 0;
    int ov_valid = 0;
    int ov_gen = 0;         /* jj_menu_dirty() value the overlay shows */
    int failed = 0;
};
static Post P;

static ID3DBlob* compile(const char* entry, const char* target)
{
    ID3DBlob *code = nullptr, *err = nullptr;
    HRESULT hr = D3DCompile(kShaders, strlen(kShaders), "jj_post", nullptr, nullptr, entry, target,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    if (FAILED(hr)) {
        fprintf(stderr, "[jj-post] shader %s failed: %s\n", entry,
                err ? (const char*)err->GetBufferPointer() : "?");
        if (err) err->Release();
        return nullptr;
    }
    if (err) err->Release();
    return code;
}

static bool make_pipeline(ID3D12Device* dev)
{
    D3D12_DESCRIPTOR_RANGE range = {};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 2;
    range.OffsetInDescriptorsFromTableStart = 0;
    D3D12_ROOT_PARAMETER params[2] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.Num32BitValues = 20;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &range;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC smp[2] = {};
    for (int i = 0; i < 2; i++) {
        smp[i].Filter = i ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        smp[i].AddressU = smp[i].AddressV = smp[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        smp[i].MaxLOD = D3D12_FLOAT32_MAX;
        smp[i].ShaderRegister = (UINT)i;
        smp[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_ROOT_SIGNATURE_DESC rsd = {};
    rsd.NumParameters = 2; rsd.pParameters = params;
    rsd.NumStaticSamplers = 2; rsd.pStaticSamplers = smp;
    ID3DBlob *sig = nullptr, *err = nullptr;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) {
        fprintf(stderr, "[jj-post] root signature: %s\n", err ? (const char*)err->GetBufferPointer() : "?");
        return false;
    }
    HRESULT hr = dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&P.rs));
    sig->Release(); if (err) err->Release();
    if (FAILED(hr)) return false;

    ID3DBlob* vs = compile("vs", "vs_5_0");
    ID3DBlob* fx = compile("ps_fxaa", "ps_5_0");
    ID3DBlob* fi = compile("ps_final", "ps_5_0");
    ID3DBlob* ov = compile("ps_overlay", "ps_5_0");
    if (!vs || !fx || !fi || !ov) return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {};
    d.pRootSignature = P.rs;
    d.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = 0xFFFFFFFFu;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.PS = { fx->GetBufferPointer(), fx->GetBufferSize() };
    bool ok = SUCCEEDED(dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&P.pso_fxaa)));
    d.PS = { fi->GetBufferPointer(), fi->GetBufferSize() };
    ok = ok && SUCCEEDED(dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&P.pso_final)));
    D3D12_RENDER_TARGET_BLEND_DESC& b = d.BlendState.RenderTarget[0];
    b.BlendEnable = TRUE;
    b.SrcBlend = D3D12_BLEND_ONE; b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; b.BlendOp = D3D12_BLEND_OP_ADD;
    b.SrcBlendAlpha = D3D12_BLEND_ONE; b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA; b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.PS = { ov->GetBufferPointer(), ov->GetBufferSize() };
    ok = ok && SUCCEEDED(dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&P.pso_overlay)));
    vs->Release(); fx->Release(); fi->Release(); ov->Release();
    if (!ok) return false;

    D3D12_DESCRIPTOR_HEAP_DESC hd = {};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 4;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&P.srv)))) return false;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 2; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&P.rtv)))) return false;
    P.srv_step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    P.rtv_step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return true;
}

static D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu(int i)
{ D3D12_CPU_DESCRIPTOR_HANDLE h = P.srv->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)i * P.srv_step; return h; }
static D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu(int i)
{ D3D12_GPU_DESCRIPTOR_HANDLE h = P.srv->GetGPUDescriptorHandleForHeapStart(); h.ptr += (UINT64)i * P.srv_step; return h; }
static D3D12_CPU_DESCRIPTOR_HANDLE rtv_cpu(int i)
{ D3D12_CPU_DESCRIPTOR_HANDLE h = P.rtv->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)i * P.rtv_step; return h; }

static void make_srv(ID3D12Resource* r, DXGI_FORMAT fmt, int slot)
{
    switch (fmt) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: fmt = DXGI_FORMAT_R8G8B8A8_UNORM; break;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: fmt = DXGI_FORMAT_B8G8R8A8_UNORM; break;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: fmt = DXGI_FORMAT_R16G16B16A16_FLOAT; break;
    default: break;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC d = {};
    d.Format = fmt;
    d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    d.Texture2D.MipLevels = 1;
    P.dev->CreateShaderResourceView(r, &d, srv_cpu(slot));
}

static ID3D12Resource* make_tex(u32 w, u32 h, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES st)
{
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h;
    d.DepthOrArraySize = 1; d.MipLevels = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1; d.Flags = flags;
    ID3D12Resource* r = nullptr;
    P.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, st, nullptr, IID_PPV_ARGS(&r));
    return r;
}

static void ensure_aa(u32 w, u32 h)
{
    if (P.aa && P.aa_w == w && P.aa_h == h) return;
    if (P.aa) P.aa->Release();       /* the GPU is idle at present time (see header) */
    P.aa = make_tex(w, h, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
    P.aa_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    P.aa_w = w; P.aa_h = h;
    P.dev->CreateRenderTargetView(P.aa, nullptr, rtv_cpu(1));
    make_srv(P.aa, DXGI_FORMAT_R8G8B8A8_UNORM, 2);
}

static void ensure_overlay(u32 w, u32 h)
{
    /* Old textures are released some frames later: the overlay can change
     * size (the window is resized) while frames that use it are in flight. */
    static ID3D12Resource* retired[8][2] = {};
    static int retired_age[8] = {};
    for (int i = 0; i < 8; i++)
        if (retired[i][0] && ++retired_age[i] > 6) {
            retired[i][0]->Release(); if (retired[i][1]) retired[i][1]->Release();
            retired[i][0] = retired[i][1] = nullptr;
        }
    if (P.ov && P.ov_w == w && P.ov_h == h) return;
    if (P.ov) {
        int k = 0;
        for (int i = 0; i < 8; i++) if (!retired[i][0]) { k = i; break; } else if (retired_age[i] > retired_age[k]) k = i;
        if (retired[k][0]) { retired[k][0]->Release(); if (retired[k][1]) retired[k][1]->Release(); }
        retired[k][0] = P.ov; retired[k][1] = P.ov_up; retired_age[k] = 0;
    }
    P.ov = make_tex(w, h, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    P.ov_pitch = (w * 4 + 255) & ~255u;
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = (UINT64)P.ov_pitch * h;
    d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    P.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ,
                                   nullptr, IID_PPV_ARGS(&P.ov_up));
    D3D12_RANGE rr = {0, 0};
    P.ov_up->Map(0, &rr, (void**)&P.ov_map);
    P.ov_w = w; P.ov_h = h; P.ov_valid = 0;
    make_srv(P.ov, DXGI_FORMAT_R8G8B8A8_UNORM, 1);
    make_srv(P.ov, DXGI_FORMAT_R8G8B8A8_UNORM, 3);
}

static void barrier(ID3D12GraphicsCommandList* l, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b)
{
    if (a == b) return;
    D3D12_RESOURCE_BARRIER br = {};
    br.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    br.Transition.pResource = r;
    br.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    br.Transition.StateBefore = a; br.Transition.StateAfter = b;
    l->ResourceBarrier(1, &br);
}

struct Consts { float src[4], uv[4], out[4], p0[4], p1[4]; };

static void draw(ID3D12GraphicsCommandList* l, ID3D12PipelineState* pso, int table, const Consts& c,
                 float x, float y, float w, float h)
{
    l->SetPipelineState(pso);
    l->SetGraphicsRootSignature(P.rs);
    l->SetGraphicsRoot32BitConstants(0, 20, &c, 0);
    l->SetGraphicsRootDescriptorTable(1, srv_gpu(table));
    D3D12_VIEWPORT vp = { x, y, w, h, 0.f, 1.f };
    D3D12_RECT sc = { (LONG)x, (LONG)y, (LONG)(x + w + 0.5f), (LONG)(y + h + 0.5f) };
    l->RSSetViewports(1, &vp);
    l->RSSetScissorRects(1, &sc);
    l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    l->DrawInstanced(3, 1, 0, 0);
}

static int present_hook(const rsx_live_present_info* pi)
{
    if (P.failed) return 1;
    ID3D12Device* dev = (ID3D12Device*)pi->device;
    if (!P.dev) {
        P.dev = dev;
        if (!make_pipeline(dev)) { P.failed = 1; fprintf(stderr, "[jj-post] disabled\n"); return 1; }
        fprintf(stderr, "[jj-post] post-processing up (surface format %u)\n", pi->src_format);
    }
    ID3D12GraphicsCommandList* l = (ID3D12GraphicsCommandList*)pi->list;
    ID3D12Resource* src = (ID3D12Resource*)pi->src;
    ID3D12Resource* bb = (ID3D12Resource*)pi->backbuffer;
    const u32 sw = pi->src_w, sh = pi->src_h, bw = pi->bb_w, bh = pi->bb_h;

    ID3D12DescriptorHeap* heaps[] = { P.srv };
    l->SetDescriptorHeaps(1, heaps);
    make_srv(src, (DXGI_FORMAT)pi->src_format, 0);
    /* What the back buffer is shown at: the window. With a resolution chosen
     * the two can differ in shape (Windows stretches one onto the other), so
     * the picture is fitted in window proportions and the menu is drawn at
     * the window's own size. */
    u32 cw = bw, ch = bh;
    { RECT rc; if (g_jj_hwnd && GetClientRect(g_jj_hwnd, &rc) && rc.right > 16 && rc.bottom > 16) {
        cw = (u32)rc.right; ch = (u32)rc.bottom; } }
    const float px_aspect = ((float)cw / (float)bw) / ((float)ch / (float)bh);  /* shown width / height of a pixel */
    ensure_overlay(cw, ch);
    barrier(l, src, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    /* Picture region of the surface and where it goes in the window. */
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    const float src_aspect = (float)sw / (float)sh;
    float target = (float)cw / (float)ch;
    if (g_jj.aspect == ASPECT_16_9) target = 16.f / 9.f;
    else if (g_jj.aspect == ASPECT_16_10) {
        target = 16.f / 10.f;
        const float keep = target / src_aspect;           /* crop the sides to 16:10 */
        if (keep < 1.f) { u0 = (1.f - keep) * 0.5f; u1 = 1.f - u0; }
    }
    float dw = (float)bw, dh = (float)bh;
    if (g_jj.aspect != ASPECT_STRETCH) {
        if (dw * px_aspect / dh > target) dw = dh * target / px_aspect; else dh = dw * px_aspect / target;
    }
    const float dx = ((float)bw - dw) * 0.5f, dy = ((float)bh - dh) * 0.5f;

    Consts c = {};
    int table = 0;                      /* [0] guest surface, [1] overlay */
    float tw = (float)sw, th = (float)sh;
    if (g_jj.aa == AA_FXAA) {
        ensure_aa(sw, sh);
        barrier(l, P.aa, P.aa_state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        D3D12_CPU_DESCRIPTOR_HANDLE rt = rtv_cpu(1);
        l->OMSetRenderTargets(1, &rt, FALSE, nullptr);
        c.src[0] = tw; c.src[1] = th; c.src[2] = 1.f / tw; c.src[3] = 1.f / th;
        draw(l, P.pso_fxaa, 0, c, 0, 0, tw, th);
        barrier(l, P.aa, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        P.aa_state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        table = 2;                      /* [2] aa target, [3] overlay */
    }

    /* Overlay upload, only while there is something to show. */
    const int show_overlay = jj_menu_render(nullptr, 0, 0, 0) != 0;
    { static int last = -1; if (show_overlay != last && getenv("JJ_KEYLOG")) {
        fprintf(stderr, "[jj-post] overlay %s%c", show_overlay ? "on" : "off", 10); last = show_overlay; } }
    const int menu_gen = jj_menu_dirty();
    if (show_overlay && (menu_gen != P.ov_gen || !P.ov_valid)) {
        P.ov_gen = menu_gen;
        /* Drawn in ordinary memory, then copied: the upload buffer is
         * write-combined, and blending reads every pixel back, which from
         * write-combined memory took seconds per redraw. */
        static std::vector<uint8_t> canvas;
        canvas.assign((size_t)P.ov_pitch * P.ov_h, 0);
        ULONGLONG t0 = GetTickCount64();
        jj_menu_render(canvas.data(), (int)P.ov_w, (int)P.ov_h, (int)P.ov_pitch);
        memcpy(P.ov_map, canvas.data(), canvas.size());
        if (getenv("JJ_KEYLOG")) fprintf(stderr, "[jj-post] overlay raster %llu ms%c", GetTickCount64() - t0, 10);
        barrier(l, P.ov, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst = {}, from = {};
        dst.pResource = P.ov; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        from.pResource = P.ov_up; from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, P.ov_w, P.ov_h, 1, P.ov_pitch };
        l->CopyTextureRegion(&dst, 0, 0, 0, &from, nullptr);
        barrier(l, P.ov, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        P.ov_valid = 1;
        if (getenv("JJ_KEYLOG")) fprintf(stderr, "[jj-post] overlay uploaded %ux%u, back buffer %ux%u%c", P.ov_w, P.ov_h, bw, bh, 10);
    }

    barrier(l, bb, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rt = rtv_cpu(0);
    dev->CreateRenderTargetView(bb, nullptr, rt);
    l->OMSetRenderTargets(1, &rt, FALSE, nullptr);
    const float black[4] = { 0, 0, 0, 1 };
    l->ClearRenderTargetView(rt, black, 0, nullptr);

    c.src[0] = tw; c.src[1] = th; c.src[2] = 1.f / tw; c.src[3] = 1.f / th;
    c.uv[0] = u0; c.uv[1] = v0; c.uv[2] = u1; c.uv[3] = v1;
    c.out[0] = dw; c.out[1] = dh; c.out[2] = 1.f / dw; c.out[3] = 1.f / dh;
    /* Sharpening scales with how much the picture is enlarged, so the slider
     * means about the same at any window size. */
    c.p0[0] = (float)g_jj.sharpen / 100.f;
    c.p0[1] = g_jj.crt ? 1.f : 0.f;
    c.p0[2] = (float)g_jj.crt_scanlines / 100.f;
    c.p0[3] = (float)g_jj.crt_curvature / 100.f;
    c.p1[0] = (float)g_jj.crt_mask / 100.f;
    draw(l, P.pso_final, table, c, dx, dy, dw, dh);

    if (show_overlay) {
        Consts oc = {};
        draw(l, P.pso_overlay, table, oc, 0, 0, (float)bw, (float)bh);
    }

    barrier(l, bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    barrier(l, src, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    return 0;
}

void jj_post_init(void)
{
    if (getenv("JJ_NO_POST")) return;
    rsx_live_draw_set_present_hook(present_hook);
}
