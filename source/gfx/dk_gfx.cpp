// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Based on Adubbz's nanovg-deko3d example (zlib), without its CApplication loop.
#include "gfx/dk_gfx.hpp"

#include <array>
#include <optional>

#include <nanovg.h>
#include <nanovg/framework/CMemPool.h>
#include <nanovg_dk.h>  // defines nvgCreateDk: include in this file only

#include "core/log.hpp"

namespace ltnx {
namespace {

constexpr unsigned kNumFramebuffers = 2;
constexpr unsigned kStaticCmdSize = 0x1000;

void onDkError(void*, const char* context, DkResult result, const char* message) {
    LOG("deko3d: %s: result %d: %s", context, int(result), message ? message : "");
}

}  // namespace

struct DkGfx::State {
    dk::UniqueDevice device;
    dk::UniqueQueue queue;

    std::optional<CMemPool> poolImages;
    std::optional<CMemPool> poolCode;
    std::optional<CMemPool> poolData;

    dk::UniqueCmdBuf cmdbuf;
    CMemPool::Handle cmdMem;

    CMemPool::Handle depthMem;
    CMemPool::Handle fbMem[kNumFramebuffers];
    dk::Image depth;
    dk::Image fb[kNumFramebuffers];
    DkCmdList fbCmdlists[kNumFramebuffers] {};
    dk::UniqueSwapchain swapchain;
    DkCmdList renderCmdlist {};

    std::optional<nvg::DkRenderer> renderer;
    NVGcontext* vg = nullptr;
    int slot = -1;
};

DkGfx::DkGfx() : s_(std::make_unique<State>()) {
    State& s = *s_;
    s.device = dk::DeviceMaker{}.setCbDebug(onDkError).create();
    s.queue = dk::QueueMaker{s.device}.setFlags(DkQueueFlags_Graphics).create();

    // Images: two 720p framebuffers, the stencil buffer and NanoVG's font atlas.
    // The icon texture cache (M2) will need its own budget on top of this.
    s.poolImages.emplace(s.device, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image, 16 * 1024 * 1024);
    s.poolCode.emplace(s.device, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code, 128 * 1024);
    s.poolData.emplace(s.device, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, 1 * 1024 * 1024);

    s.cmdbuf = dk::CmdBufMaker{s.device}.create();
    s.cmdMem = s.poolData->allocate(kStaticCmdSize);
    s.cmdbuf.addMemory(s.cmdMem.getMemBlock(), s.cmdMem.getOffset(), s.cmdMem.getSize());

    // Stencil buffer: NanoVG fills paths with the stencil.
    dk::ImageLayout depthLayout;
    dk::ImageLayoutMaker{s.device}
        .setFlags(DkImageFlags_UsageRender | DkImageFlags_HwCompression)
        .setFormat(DkImageFormat_S8)
        .setDimensions(kWidth, kHeight)
        .initialize(depthLayout);
    s.depthMem = s.poolImages->allocate(depthLayout.getSize(), depthLayout.getAlignment());
    s.depth.initialize(depthLayout, s.depthMem.getMemBlock(), s.depthMem.getOffset());

    dk::ImageLayout fbLayout;
    dk::ImageLayoutMaker{s.device}
        .setFlags(DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression)
        .setFormat(DkImageFormat_RGBA8_Unorm)
        .setDimensions(kWidth, kHeight)
        .initialize(fbLayout);

    std::array<DkImage const*, kNumFramebuffers> fbArray {};
    for (unsigned i = 0; i < kNumFramebuffers; ++i) {
        s.fbMem[i] = s.poolImages->allocate(fbLayout.getSize(), fbLayout.getAlignment());
        s.fb[i].initialize(fbLayout, s.fbMem[i].getMemBlock(), s.fbMem[i].getOffset());
        dk::ImageView color {s.fb[i]}, depth {s.depth};
        s.cmdbuf.bindRenderTargets(&color, &depth);
        s.fbCmdlists[i] = s.cmdbuf.finishList();
        fbArray[i] = &s.fb[i];
    }
    s.swapchain = dk::SwapchainMaker{s.device, nwindowGetDefault(), fbArray}.create();

    dk::RasterizerState rasterizer;
    dk::ColorState color;
    dk::ColorWriteState colorWrite;
    s.cmdbuf.setViewports(0, {{0.0f, 0.0f, float(kWidth), float(kHeight), 0.0f, 1.0f}});
    s.cmdbuf.setScissors(0, {{0, 0, kWidth, kHeight}});
    s.cmdbuf.clearColor(0, DkColorMask_RGBA, 3 / 255.0f, 52 / 255.0f, 59 / 255.0f, 1.0f);
    s.cmdbuf.clearDepthStencil(true, 1.0f, 0xFF, 0);
    s.cmdbuf.bindRasterizerState(rasterizer);
    s.cmdbuf.bindColorState(color);
    s.cmdbuf.bindColorWriteState(colorWrite);
    s.renderCmdlist = s.cmdbuf.finishList();

    s.renderer.emplace(kWidth, kHeight, s.device, s.queue, *s.poolImages, *s.poolCode, *s.poolData);
    s.vg = nvgCreateDk(&*s.renderer, NVG_ANTIALIAS | NVG_STENCIL_STROKES);
    if (!s.vg) LOG("gfx: nvgCreateDk failed");
}

DkGfx::~DkGfx() {
    State& s = *s_;
    s.queue.waitIdle();
    if (s.vg) nvgDeleteDk(s.vg);
    s.renderer.reset();
    s.cmdbuf.clear();
    s.swapchain.destroy();
    for (auto& m : s.fbMem) m.destroy();
    s.depthMem.destroy();
    s.cmdMem.destroy();
    // The rest (command buffer, pools, queue, device) goes in reverse
    // declaration order when State is destroyed.
}

NVGcontext* DkGfx::nvg() const { return s_->vg; }

NVGcontext* DkGfx::beginFrame() {
    State& s = *s_;
    if (!s.vg) return nullptr;
    s.slot = s.queue.acquireImage(s.swapchain);
    s.queue.submitCommands(s.fbCmdlists[s.slot]);
    s.queue.submitCommands(s.renderCmdlist);
    nvgBeginFrame(s.vg, float(kWidth), float(kHeight), 1.0f);
    return s.vg;
}

void DkGfx::endFrame() {
    State& s = *s_;
    if (!s.vg || s.slot < 0) return;
    nvgEndFrame(s.vg);
    s.queue.presentImage(s.swapchain, s.slot);
    s.slot = -1;
}

}  // namespace ltnx
