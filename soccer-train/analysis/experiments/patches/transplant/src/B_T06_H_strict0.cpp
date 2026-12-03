
#include "../donors/astra_configurable.hpp"
#include "../donors/donor_neon.hpp"
static const soccer::Config G_CFG;
static pitch::V donor_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    soccer::Obs o = pitch::obs_from_state(s);
    double ax5[5], ay5[5];
    soccer::Action a = bot_neon::infer(G_CFG, o, false, false, false, out5 ? ax5 : nullptr, out5 ? ay5 : nullptr);
    if (out5 && out_n) {
        for (int i = 0; i < 5; ++i) out5[i] = {ax5[i], ay5[i]};
        *out_n = 5;
    }
    return {double(a.ax), double(a.ay)};
}

static void init_variant() {
    bot_neon::init_once();
    pitch::HOOKS.move_fn = donor_move;
    pitch::SCFG.kick_cands = 2;
    pitch::SCFG.kick_len = 7;
    pitch::SCFG.kick_move_stride = 10;
    pitch::SCFG.follow_top = 0;
    pitch::SCFG.reply_budget = 0;
    pitch::SCFG.tape_stride = 0;
    pitch::SCFG.coord_extra_branch = false;
    pitch::SCFG.use_mate_sim = false;
    pitch::SCFG.use_after_release = false;
    pitch::SCFG.max_move_cands = 6;
}

int main() {
    init_variant();
    char header[512];
    for (int i = 0; i < 7; i++) if (!std::fgets(header, sizeof(header), stdin)) return 0;
    int idx = 0; std::sscanf(header, "%d", &idx);
    long long in[29]; int64_t r[30], a[5]; r[29] = idx;
    while (std::scanf("%lld", in) == 1) {
        for (int i = 1; i < 29; i++) if (std::scanf("%lld", in + i) != 1) return 0;
        for (int i = 0; i < 29; i++) r[i] = in[i];
        pitch::act(r, a);
        std::printf("%d %d %d %d %d\n", int(a[0]), int(a[1]), int(a[2]), int(a[3]), int(a[4]));
        std::fflush(stdout);
    }
    return 0;
}
