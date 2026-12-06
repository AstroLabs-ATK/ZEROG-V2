// Host-side test of the 8BitDo Pro 3 decoder in VitaControl, fed with the user's recorded reports.
// Not a Vita test: the Bluetooth, heap and button definitions are stubs/headers only.
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <psp2kern/bt.h>
#include <psp2kern/ctrl.h>

#include "controller.h"
#include "mempool.h"
#include "controllers/eightbitdo_pro3_controller.h"
#include "probe_data.h"

// ---- stubs for the kernel calls the code under test makes ----
static unsigned short gVidPid[2];
static int gTransfers; static unsigned gLastType; static size_t gLastLen;
extern "C" {
int ksceBtGetVidPid(unsigned int, unsigned int, unsigned short v[2]) { v[0] = gVidPid[0]; v[1] = gVidPid[1]; return 0; }
int ksceBtHidTransfer(unsigned int, unsigned int, SceBtHidRequest *r) { gTransfers++; gLastType = r->type; gLastLen = r->length; return 0; }
void *ksceKernelAllocHeapMemory(SceUID, SceSize n) { return malloc(n); }
int ksceKernelFreeHeapMemory(SceUID, void *p) { free(p); return 0; }
}
SceUID Mempool::uid = 1;

static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t feed(Controller &c, const ProbeReport &r)
{
    uint8_t buf[0x100] = {};
    buf[0] = r.id;
    memcpy(buf + 1, r.data, 31);
    c.processReport(buf, sizeof(buf));
    return c.getControlData()->buttons;
}

static const ProbeReport *findOpt(const char *name)
{
    for (const ProbeReport &r : kProbe) if (!strcmp(r.name, name)) return &r;
    return nullptr;
}

static const ProbeReport *find(const char *name)
{
    const ProbeReport *r = findOpt(name);
    if (!r) { printf("missing probe entry %s\n", name); exit(2); }
    return r;
}

int main()
{
    gVidPid[0] = 0x2DC8; gVidPid[1] = 0x6009;
    Controller *c = Controller::makeController(1, 2, 0);
    CHECK(c != nullptr, "2DC8:6009 should create a controller");
    CHECK(gTransfers == 1 && gLastType == HID_REQUEST_WRITE, "constructor sends one write request (got %d, type %u)", gTransfers, gLastType);
    gVidPid[1] = 0x600A; CHECK(Controller::makeController(1, 2, 0) == nullptr, "other 8BitDo pid must not match");
    gVidPid[0] = 0x2DC9; gVidPid[1] = 0x6009; CHECK(Controller::makeController(1, 2, 0) == nullptr, "other vid must not match");
    gVidPid[0] = 0x057E; gVidPid[1] = 0x2009; Controller *sw = Controller::makeController(1, 2, 0);
    CHECK(sw != nullptr, "existing Switch Pro entry still matches"); Mempool::free(sw);

    // In the second recording the D-pad left press was missed (hat byte stayed 0x0f), so that entry comes from the first recording only
    const uint32_t SKIP_RUN2 = 0xFFFFFFFF;
    struct E { const char *name; uint32_t want; } expect[] = {
        {"neutral", 0},
        {"A (right face, east)", SCE_CTRL_CIRCLE}, {"B (bottom face, south)", SCE_CTRL_CROSS},
        {"X (top face, north)", SCE_CTRL_TRIANGLE}, {"Y (left face, west)", SCE_CTRL_SQUARE},
        {"L1 / left bumper", SCE_CTRL_L1}, {"R1 / right bumper", SCE_CTRL_R1},
        {"L2 / left trigger (full)", SCE_CTRL_LTRIGGER}, {"R2 / right trigger (full)", SCE_CTRL_RTRIGGER},
        {"Select / minus", SCE_CTRL_SELECT}, {"Start / plus", SCE_CTRL_START},
        {"Home / guide", 0}, {"Home / guide (hold 2 seconds)", 0},
        {"Left stick click", SCE_CTRL_L3}, {"Right stick click", SCE_CTRL_R3},
        {"D-pad up", SCE_CTRL_UP}, {"D-pad right", SCE_CTRL_RIGHT}, {"D-pad down", SCE_CTRL_DOWN}, {"D-pad left", SKIP_RUN2},
        {"Left stick left", 0}, {"Left stick right", 0}, {"Left stick up", 0}, {"Left stick down", 0},
        {"Right stick left", 0}, {"Right stick right", 0}, {"Right stick up", 0}, {"Right stick down", 0},
        {"PL (left back paddle)", SCE_CTRL_EXT2}, {"PR (right back paddle)", SCE_CTRL_EXT2},
        {"Star / screenshot button (skip if none)", SCE_CTRL_EXT1},
        {"Any other button not listed (skip if none)", SCE_CTRL_PSBUTTON},
    };
    for (const E &e : expect)
    {
        uint32_t want = (e.want == SKIP_RUN2) ? 0 : e.want;
        if (e.want != SKIP_RUN2)
        {
            uint32_t got = feed(*c, *find(e.name));
            CHECK(got == want, "%s: buttons 0x%08x, wanted 0x%08x", e.name, got, want);
        }
        // The first recording (no paddle/star/extra steps) must decode the same way where it has the entry
        std::string old = std::string("run1/") + e.name;
        if (const ProbeReport *r1 = findOpt(old.c_str()))
        {
            uint32_t w1 = (e.want == SKIP_RUN2) ? (uint32_t)SCE_CTRL_LEFT : e.want;
            uint32_t got1 = feed(*c, *r1);
            CHECK(got1 == w1, "%s: buttons 0x%08x, wanted 0x%08x", old.c_str(), got1, w1);
        }
    }

    // Sticks: values pass straight through; 0 is up/left, 255 is down/right
    struct S { const char *name; int lx, ly, rx, ry; } sticks[] = {
        {"Left stick left", 0, -1, -1, -1}, {"Left stick right", 255, -1, -1, -1},
        {"Left stick up", -1, 0, -1, -1}, {"Left stick down", -1, 255, -1, -1},
        {"Right stick left", -1, -1, 0, -1}, {"Right stick right", -1, -1, 255, -1},
        {"Right stick up", -1, -1, -1, 0}, {"Right stick down", -1, -1, -1, 255},
    };
    for (const S &s : sticks)
    {
        feed(*c, *find(s.name)); const ControlData *d = c->getControlData();
        if (s.lx >= 0) CHECK(d->leftX == s.lx,  "%s: leftX %d", s.name, d->leftX);
        if (s.ly >= 0) CHECK(d->leftY == s.ly,  "%s: leftY %d", s.name, d->leftY);
        if (s.rx >= 0) CHECK(d->rightX == s.rx, "%s: rightX %d", s.name, d->rightX);
        if (s.ry >= 0) CHECK(d->rightY == s.ry, "%s: rightY %d", s.name, d->rightY);
    }
    feed(*c, *find("neutral")); const ControlData *n = c->getControlData();
    CHECK(n->leftX == 128 && n->leftY == 127 && n->rightX == 127 && n->rightY == 128, "neutral sticks %d %d %d %d", n->leftX, n->leftY, n->rightX, n->rightY);

    // Synthetic cases (not in the recording): diagonals, wrong report id, short buffer, half-pulled trigger
    uint8_t buf[0x100] = {}; memcpy(buf + 1, find("neutral")->data, 31); buf[0] = 4;
    buf[1] = 1; c->processReport(buf, sizeof(buf));
    CHECK(c->getControlData()->buttons == (SCE_CTRL_UP | SCE_CTRL_RIGHT), "hat 1 should be up+right, got 0x%x", c->getControlData()->buttons);
    buf[1] = 5; c->processReport(buf, sizeof(buf));
    CHECK(c->getControlData()->buttons == (SCE_CTRL_DOWN | SCE_CTRL_LEFT), "hat 5 should be down+left");
    buf[1] = 0xFF; buf[7] = 0x90; c->processReport(buf, sizeof(buf));
    CHECK(c->getControlData()->buttons == SCE_CTRL_LTRIGGER, "analog L2 at 0x90 counts, got 0x%x", c->getControlData()->buttons);
    buf[7] = 0x7F; c->processReport(buf, sizeof(buf));
    CHECK(c->getControlData()->buttons == 0, "analog L2 at 0x7f does not count");
    buf[8] = 0xFF; buf[0] = 0x30; c->processReport(buf, sizeof(buf));
    CHECK(c->getControlData()->buttons == 0, "report id 0x30 is ignored (state kept from last good report)");
    buf[0] = 4; uint32_t before = c->getControlData()->buttons; c->processReport(buf, 5);
    CHECK(c->getControlData()->buttons == before, "a 5-byte length is ignored");
    uint8_t zero[0x100] = {}; c->processReport(zero, sizeof(zero));
    CHECK(c->getControlData()->buttons == before, "all-zero buffer (id 0) is ignored");

    Mempool::free(c);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
