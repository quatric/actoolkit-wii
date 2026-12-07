/* The save inspector: see inspector.h. Dear ImGui draws the hex grid and the readout (pointer clicks and the scroll
 * bar go to it); the D-pad, the key chips and the app's own number and list widgets do the rest, so ImGui needs
 * no text input or gamepad navigation of its own. */
#include <float.h>
#include <stdio.h>
#include <string.h>

#include "imgui.h"
#include "imgui_impl_gx.h"

extern "C" {
#include "ui.h"
}
#include "inspector.h"

static const int TOP = 40, FOOT = 38, COLS = 16;   /* ui.c's title bar and key bar */

static void init_once()
{
    static bool done;
    if (done) return;
    done = true;
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = NULL;
    io.LogFilename = NULL;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;   /* ui_end draws the pointer */
    ImGui::StyleColorsDark();
    ImGuiStyle &st = ImGui::GetStyle();
    st.FontSizeBase = 15.0f;
    st.WindowRounding = 0;
    st.WindowBorderSize = 0;
    st.ScrollbarSize = 20;   /* wide enough to grab with a Wii Remote */
    st.Colors[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);   /* the app's background shows through */
    st.Colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    ImGui_ImplGX_Init();
}

struct ctx_t {
    uint8_t *buf;
    size_t len;
    const uint8_t *orig;   /* NULL: nothing to compare with */
    const insp_region_t *rg;
    int nrg;
};

static const insp_region_t *region_at(const ctx_t &c, size_t off)
{
    const insp_region_t *best = NULL;
    for (int i = 0; i < c.nrg; i++)
        if (off >= c.rg[i].off && off - c.rg[i].off < c.rg[i].len && (!best || c.rg[i].len < best->len)) best = &c.rg[i];
    return best;
}

static uint32_t be(const ctx_t &c, size_t off, int n)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v = v << 8 | (off + i < c.len ? c.buf[off + i] : 0);
    return v;
}

static size_t count_changes(const ctx_t &c)
{
    size_t n = 0;
    if (c.orig)
        for (size_t i = 0; i < c.len; i++) n += c.buf[i] != c.orig[i];
    return n;
}

/* the next (dir 1) or previous (dir -1) changed run after the one the cursor is in; cur when there is none */
static size_t step_change(const ctx_t &c, size_t cur, int dir)
{
    if (!c.orig) return cur;
    size_t i = cur;
    if (dir > 0) {
        while (i < c.len && c.buf[i] != c.orig[i]) i++;
        while (i < c.len && c.buf[i] == c.orig[i]) i++;
        return i < c.len ? i : cur;
    }
    while (i > 0 && c.buf[i] != c.orig[i]) i--;
    while (i > 0 && c.buf[i] == c.orig[i]) i--;
    if (c.buf[i] == c.orig[i]) return cur;
    while (i > 0 && c.buf[i - 1] != c.orig[i - 1]) i--;   /* to the start of that run */
    return i;
}

static void region_row(int i, char *out, size_t n, void *p)
{
    const ctx_t &c = *(const ctx_t *)p;
    snprintf(out, n, "%-28s %06X  +%X", c.rg[i].name, (unsigned)c.rg[i].off, (unsigned)c.rg[i].len);
}

/* A, or a click on the cursor's cell: write a value at the cursor, or put a changed run back as it was */
static bool edit_at(ctx_t &c, size_t cur)
{
    static const char *const m[] = { "Byte (u8)", "u16 (big-endian)", "u32 (big-endian)", "Put back the original bytes here" };
    bool changed_here = c.orig && c.buf[cur] != c.orig[cur];
    char title[40];
    snprintf(title, sizeof title, "Edit at %06X", (unsigned)cur);
    int r = ui_menu(title, m, changed_here ? 4 : 3, 0);
    if (r < 0) return false;
    if (r == 3) {
        size_t a = cur, b = cur;
        while (a > 0 && c.buf[a - 1] != c.orig[a - 1]) a--;
        while (b < c.len && c.buf[b] != c.orig[b]) b++;
        memcpy(c.buf + a, c.orig + a, b - a);
        return true;
    }
    int n = 1 << r;
    if (cur + n > c.len) return false;
    uint32_t v = be(c, cur, n);
    if (!ui_hex(title, m[r], &v, n * 2)) return false;
    for (int i = 0; i < n; i++) c.buf[cur + i] = v >> (8 * (n - 1 - i));
    return true;
}

bool inspector_run(const char *title, uint8_t *buf, size_t len, const uint8_t *orig, size_t origlen,
                   const insp_region_t *regions, int nregions, insp_note_fn note, void *nctx)
{
    if (!buf || !len) return false;
    init_once();
    ctx_t c = { buf, len, orig && origlen == len ? orig : NULL, regions, nregions };
    ImGuiIO &io = ImGui::GetIO();
    size_t cur = 0, nchanged = count_changes(c);
    bool any = false, follow = true;
    const ImVec4 C_CHANGED(1.0f, 0.45f, 0.40f, 1.0f), C_DIM(0.55f, 0.60f, 0.72f, 1.0f), C_ACC(1.0f, 0.85f, 0.38f, 1.0f);
    for (;;) {
        u32 k = ui_begin();
        k |= ui_page(title, c.orig ? "A: Edit  1: Go to  2: Regions  -/+: Change  B: Back" : "A: Edit  1: Go to  2: Regions  B: Back");
        int px, py;
        bool ptr = ui_pointer(&px, &py);
        io.DisplaySize = ImVec2((float)ui_screen_w(), (float)ui_screen_h());
        io.DeltaTime = 1.0f / 60.0f;
        io.AddMousePosEvent(ptr ? (float)px : -FLT_MAX, ptr ? (float)py : -FLT_MAX);
        io.AddMouseButtonEvent(0, ptr && (ui_held() & UI_A));

        size_t step = (k & UI_UP) || (k & UI_DOWN) ? COLS : 1;
        if ((k & (UI_UP | UI_LEFT)) && cur >= step) cur -= step, follow = true;
        if ((k & (UI_DOWN | UI_RIGHT)) && cur + step < len) cur += step, follow = true;
        bool want_edit = (k & UI_A) && !ptr;

        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, TOP));
        ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, io.DisplaySize.y - TOP - FOOT));
        ImGui::Begin("##inspector", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                              ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus);
        const insp_region_t *rg = region_at(c, cur);
        if (rg) ImGui::Text("%06X  %s +%X", (unsigned)cur, rg->name, (unsigned)(cur - rg->off));
        else ImGui::Text("%06X", (unsigned)cur);
        ImGui::TextColored(C_DIM, "u8 %02X (%u)   u16 %04X (%u)   u32 %08X", (unsigned)be(c, cur, 1), (unsigned)be(c, cur, 1),
                           (unsigned)be(c, cur, 2), (unsigned)be(c, cur, 2), (unsigned)be(c, cur, 4));
        char line[96] = "";
        if (note) note(cur, line, sizeof line, nctx);
        if (c.orig && buf[cur] != c.orig[cur]) ImGui::TextColored(C_CHANGED, "was %02X   %s", c.orig[cur], line);
        else if (c.orig) ImGui::TextColored(C_DIM, "%u byte(s) changed   %s", (unsigned)nchanged, line);
        else ImGui::TextColored(C_DIM, "%s", line);
        ImGui::Separator();

        ImGui::BeginChild("##hex", ImVec2(0, 0), 0, ImGuiWindowFlags_NoNav);
        const float rowh = ImGui::GetTextLineHeightWithSpacing(), cw = ImGui::CalcTextSize("0").x;
        const float x_hex = cw * 8, x_asc = x_hex + cw * (COLS * 3 + 2);
        if (follow) {
            float y = (float)(cur / COLS) * rowh, sy = ImGui::GetScrollY(), h = ImGui::GetWindowHeight();
            if (y < sy) ImGui::SetScrollY(y);
            else if (y + rowh > sy + h) ImGui::SetScrollY(y + rowh - h);
            follow = false;
        }
        ImGuiListClipper clip;
        clip.Begin((int)((len + COLS - 1) / COLS), rowh);
        while (clip.Step())
            for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
                size_t base = (size_t)r * COLS;
                ImGui::TextColored(C_DIM, "%06X", (unsigned)base);
                char asc[COLS + 1];
                int na = 0;
                for (int col = 0; col < COLS && base + col < len; col++) {
                    size_t o = base + col;
                    ImGui::SameLine(x_hex + cw * (col * 3 + (col >= 8)));
                    bool ch = c.orig && buf[o] != c.orig[o];
                    if (ch) ImGui::PushStyleColor(ImGuiCol_Text, C_CHANGED);
                    else if (o == cur) ImGui::PushStyleColor(ImGuiCol_Text, C_ACC);
                    char lab[4];
                    snprintf(lab, sizeof lab, "%02X", buf[o]);
                    ImGui::PushID((int)o);
                    if (ImGui::Selectable(lab, o == cur, 0, ImVec2(cw * 2, 0))) {
                        if (o == cur) want_edit = true;
                        cur = o;
                    }
                    ImGui::PopID();
                    if (ch || o == cur) ImGui::PopStyleColor();
                    asc[na++] = buf[o] >= 0x20 && buf[o] < 0x7F ? (char)buf[o] : '.';
                }
                asc[na] = 0;
                ImGui::SameLine(x_asc);
                ImGui::TextColored(C_DIM, "%s", asc);
            }
        ImGui::EndChild();
        ImGui::End();
        ImGui::Render();
        ImGui_ImplGX_RenderDrawData(ImGui::GetDrawData());
        ui_restore_gx();
        ui_end();

        /* the app's own widgets run between ImGui frames */
        if (k & UI_B) return any;
        if (want_edit && edit_at(c, cur)) any = true, nchanged = count_changes(c);
        if (k & UI_ONE) {
            uint32_t v = (uint32_t)cur;
            if (ui_hex("Go to", "Offset", &v, len > 0xFFFFFF ? 8 : 6)) cur = v < len ? v : len - 1, follow = true;
        }
        if ((k & UI_TWO) && nregions > 0) {
            int r = ui_list("Regions", nregions, region_row, &c, 0, "A: Go to  B: Back", 0, NULL);
            if (r >= 0) cur = regions[r].off < len ? regions[r].off : cur, follow = true;
        }
        if (k & UI_PLUS) cur = step_change(c, cur, 1), follow = true;
        if (k & UI_MINUS) cur = step_change(c, cur, -1), follow = true;
    }
}
