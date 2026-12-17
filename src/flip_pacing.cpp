#include "flip_pacing.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>

#include "ps2_host_present.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/gs/gs_backend.h"
#include "scene_timing.h"
#include "watchdog.h"

namespace rg::graphics
{
namespace
{

using Clock = std::chrono::steady_clock;

// GfxFlipBuffersMaybe: waits for the vsync interval, then copies the frame
// into the display buffer through the GIF; once it returns, that copy is in
// the GS stream.
constexpr uint32_t kGfxFlipBuffers = 0x00143650u;
// Without a flip for this long the game is not drawing frames of its own.
constexpr auto kFlipTimeout = std::chrono::milliseconds(200);

// Set on the presenter thread when it was handed no frame: the frontend
// then falls back to Flush, Sync and Present, which would drain the worker
// queue for nothing.
thread_local bool t_nothingToPresent = false;

class FlipPacedBackend final : public GSRasterBackend
{
public:
    explicit FlipPacedBackend(std::unique_ptr<GSRasterBackend> inner) : m_inner(std::move(inner)) {}

    // The game's thread, after each flip.
    void onGuestFlip()
    {
        GSPresentationRequest request;
        {
            std::lock_guard lock(m_mutex);
            if (!m_haveRequest)
            {
                return;
            }
            request = m_lastRequest;
        }
        // Queued behind the flip's copy: it shows exactly that frame.
        GSPresentationTicket ticket = m_inner->PreparePresentation(request);
        std::lock_guard lock(m_mutex);
        // From upstream (9c2a44f, b477676, 6e44109): up to two flips are held and
        // the presenter takes the newest one already done, else the oldest.
        // Taking only the newest locked the display to half rate once the GS
        // worker ran a frame behind (the presenter waited two frames for a flip
        // just queued, and the one between was replaced unseen).
        m_flips.push_back(std::move(ticket));
        prune();
        m_lastFlip = Clock::now();
        m_hasPending.store(!m_flips.empty(), std::memory_order_release);
    }

    // A flip waits for the presenter to take it. Every pass of the presenter
    // asks, so without the lock.
    bool hasPending() const { return m_hasPending.load(std::memory_order_acquire); }

    void Initialize(uint8_t *vram, uint32_t vramSize) override { m_inner->Initialize(vram, vramSize); }
    void Reset() override
    {
        {
            std::lock_guard lock(m_mutex);
            m_flips.clear();
            m_hasPending.store(false, std::memory_order_release);
        }
        m_inner->Reset();
    }
    bool IsPresentationReady(const GSPresentationTicket &ticket) const override
    {
        return m_inner->IsPresentationReady(ticket);
    }
    void SubmitNativeMesh(const GSNativeMesh &mesh, const GSDrawState &state) override
    {
        m_inner->SubmitNativeMesh(mesh, state);
    }
    void Submit(const GSPrimitiveBatch &batch) override { m_inner->Submit(batch); }
    void SubmitMany(const GSPrimitiveBatch *const *batches, size_t count) override
    {
        m_inner->SubmitMany(batches, count);
    }
    void BeginTransfer(const GSTransferCommand &command) override { m_inner->BeginTransfer(command); }
    void UploadImage(const uint8_t *data, uint32_t sizeBytes) override { m_inner->UploadImage(data, sizeBytes); }
    void Flush() override
    {
        if (!t_nothingToPresent)
        {
            m_inner->Flush();
        }
    }
    void TextureFlush() override { m_inner->TextureFlush(); }
    void Sync(GSSyncReason reason) override
    {
        if (!(t_nothingToPresent && reason == GSSyncReason::Presentation))
        {
            m_inner->Sync(reason);
        }
    }
    PresentationFrame Present(const GSPresentationRequest &request) override
    {
        if (t_nothingToPresent)
        {
            t_nothingToPresent = false;
            return {};
        }
        return m_inner->Present(request);
    }
    bool ClearFramebuffer(const GSContext &context, uint32_t rgba) override
    {
        return m_inner->ClearFramebuffer(context, rgba);
    }
    uint32_t ConsumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes) override
    {
        return m_inner->ConsumeLocalToHostBytes(dst, maxBytes);
    }
    uint32_t ReadVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y) const override
    {
        return m_inner->ReadVram(psm, base, bw, x, y);
    }
    void WriteVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y, uint32_t value) override
    {
        m_inner->WriteVram(psm, base, bw, x, y, value);
    }
    void SnapshotVram(std::vector<uint8_t> &out) const override { m_inner->SnapshotVram(out); }
    GSTransferSnapshot GetTransferSnapshot() const override { return m_inner->GetTransferSnapshot(); }
    bool SupportsPreparedPresentation() const override { return m_inner->SupportsPreparedPresentation(); }
    bool QueuesPreparedPresentation() const override { return m_inner->QueuesPreparedPresentation(); }

    // The presenter thread, at each new guest vblank.
    GSPresentationTicket PreparePresentation(const GSPresentationRequest &request) override
    {
        {
            std::lock_guard lock(m_mutex);
            m_lastRequest = request;
            m_haveRequest = true;
            if (Clock::now() - m_lastFlip < kFlipTimeout)
            {
                GSPresentationTicket ticket;
                if (!m_flips.empty())
                {
                    const size_t take = newestReady().value_or(0u);
                    ticket = std::move(m_flips[take]);
                    m_flips.erase(m_flips.begin(), m_flips.begin() + static_cast<std::ptrdiff_t>(take) + 1);
                }
                m_hasPending.store(!m_flips.empty(), std::memory_order_release);
                t_nothingToPresent = !ticket;
                return ticket;
            }
            m_flips.clear();
            m_hasPending.store(false, std::memory_order_release);
        }
        return m_inner->PreparePresentation(request);
    }
    PresentationFrame DisplayPreparedPresentation(const GSPresentationTicket &ticket) override
    {
        return m_inner->DisplayPreparedPresentation(ticket);
    }
    void CancelPreparedPresentations() noexcept override
    {
        {
            std::lock_guard lock(m_mutex);
            m_flips.clear();
            m_hasPending.store(false, std::memory_order_release);
        }
        m_inner->CancelPreparedPresentations();
    }

private:
    std::unique_ptr<GSRasterBackend> m_inner;
    std::mutex m_mutex;
    GSPresentationRequest m_lastRequest{};
    bool m_haveRequest = false;
    // The flips not presented yet, oldest first, at most kHeldFlips: each holds
    // one of the backend's three presentation slots once prepared, and the
    // presenter holds a third.
    std::deque<GSPresentationTicket> m_flips;
    Clock::time_point m_lastFlip{};
    std::atomic<bool> m_hasPending{false};

    static constexpr size_t kHeldFlips = 2u;

    // Under m_mutex.
    std::optional<size_t> newestReady() const
    {
        for (size_t i = m_flips.size(); i-- > 0u;)
        {
            if (m_inner->IsPresentationReady(m_flips[i]))
            {
                return i;
            }
        }
        return std::nullopt;
    }

    // Under m_mutex: a flip older than one already done is never taken, and past
    // kHeldFlips the oldest (which the presenter would wait on) and the newest stay.
    void prune()
    {
        if (const std::optional<size_t> ready = newestReady(); ready && *ready > 0u)
        {
            m_flips.erase(m_flips.begin(), m_flips.begin() + static_cast<std::ptrdiff_t>(*ready));
        }
        // RG_PRESENT_LATEST=1: only the newest flip is held, as before.
        static const bool latestOnly = [] {
            const char *value = std::getenv("RG_PRESENT_LATEST");
            return value && *value && std::strcmp(value, "0") != 0;
        }();
        const size_t held = latestOnly ? 1u : kHeldFlips;
        while (m_flips.size() > held)
        {
            m_flips.erase(m_flips.begin() + static_cast<std::ptrdiff_t>(held - 1u));
        }
    }
};

FlipPacedBackend *g_paced = nullptr;
PS2Runtime::RecompiledFunction g_originalFlip = nullptr;
std::atomic<uint64_t> g_flips{0u};
PS2Runtime *g_runtime = nullptr;

// From upstream (22b69b9): the game's flip returns at the same guest tick the
// runtime's presenter loop looks at, so a flip landing a moment after that look
// waited a whole tick: at 60 fps frames were shown 0 and 2 ticks apart in turn,
// one replaced unseen (50-54 shown a second instead of 58-60). The presenter
// calls this on every pass (patch 0033); between ticks it shows a flip that is
// waiting through the GS's latch at once. RG_PRESENT_TICK=1 keeps the old rule.
bool presentHook(void *, bool newTick)
{
    static const bool onlyAtTick = [] {
        const char *value = std::getenv("RG_PRESENT_TICK");
        return value && *value && *value != '0';
    }();
    if (onlyAtTick || newTick || !g_paced || !g_runtime || !g_paced->hasPending())
    {
        return false;
    }
    g_runtime->gs().latchHostPresentationFrame();
    return true;
}

void afterFlip(uint8_t *rdram, R5900Context *, PS2Runtime *runtime, uint32_t)
{
    g_flips.fetch_add(1u, std::memory_order_relaxed);
    if (g_paced)
    {
        g_paced->onGuestFlip();
    }
    // Reads the game's data after a whole frame, on the game's thread (watchdog.h).
    rg::watchdog::onFrame(rdram, runtime);
}

void flipHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // The vsync interval this flip waits for (RG_FPS=60).
    rg::timing::beforeFlip(rdram, ctx, runtime);
    // Its vsync wait blocks on a fiber and keeps this native frame, but a
    // safe point inside the flip unwinds it: the frame is presented when the
    // flip has really returned (return_hook.h).
    rg::hooks::callThen(g_originalFlip, rdram, ctx, runtime, &afterFlip, 0u);
}

} // namespace

std::unique_ptr<GSRasterBackend> paceOnFlips(std::unique_ptr<GSRasterBackend> backend)
{
    const char *mode = std::getenv("RG_PRESENT");
    if ((mode && std::strcmp(mode, "vblank") == 0) || !backend->QueuesPreparedPresentation())
    {
        return backend;
    }
    auto paced = std::make_unique<FlipPacedBackend>(std::move(backend));
    g_paced = paced.get();
    return paced;
}

void installFlipHook(PS2Runtime &runtime)
{
    // Also without pacing: the hook counts the flips for the menu's frame
    // rate.
    g_originalFlip = runtime.lookupFunction(kGfxFlipBuffers);
    if (!g_originalFlip || !runtime.replaceFunction(kGfxFlipBuffers, &flipHook))
    {
        std::fprintf(stderr, "[rg] flip hook: 0x%08X is not in the function table; presenting at vblanks\n",
                     kGfxFlipBuffers);
        g_paced = nullptr;
        return;
    }
    if (g_paced)
    {
        g_runtime = &runtime;
        ps2SetHostPresentHook(&presentHook, nullptr);
        std::printf("[rg] presenting on the game's flips\n");
    }
}

uint64_t guestFlips()
{
    return g_flips.load(std::memory_order_relaxed);
}

} // namespace rg::graphics
