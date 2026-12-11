// A port of Cat.swift and CatActor.swift from RoboDust for macOS by Raufan
// (github.com/muhraufan/robodust, MIT).

#include "cat.h"
#include "sim.h"

std::function<std::vector<RectF>()> g_catWindows;

const CatCoat CatCoat::ginger{ { 0.70f, 0.49f, 0.30f }, { 0.50f, 0.30f, 0.16f }, { 0.92f, 0.80f, 0.62f }, 1, 1 };
const CatCoat CatCoat::tuxedo{ { 0.20f, 0.20f, 0.22f }, { 0.20f, 0.20f, 0.22f }, { 0.86f, 0.85f, 0.83f }, 1, 2 };
const CatCoat CatCoat::charcoal{ { 0.17f, 0.175f, 0.19f }, { 0.17f, 0.175f, 0.19f }, { 0.17f, 0.175f, 0.19f }, 0, 0 };
const CatCoat CatCoat::silver{ { 0.63f, 0.63f, 0.62f }, { 0.40f, 0.40f, 0.40f }, { 0.91f, 0.90f, 0.88f }, 1, 1 };

static bool phaseIn(Phase p, std::initializer_list<Phase> list) {
    for (Phase q : list) if (p == q) return true;
    return false;
}
static bool over(const Sim& sim) {
    return phaseIn(sim.phase, { Phase::done, Phase::tidying, Phase::tidied, Phase::puttingBack, Phase::leaving, Phase::finished });
}

// MARK: - Poses

CatU CatPose::uniforms(const CatCoat& coat, float time) const {
    V2 f(std::cos(heading), std::sin(heading)), s = f.perp();
    auto P = [&](float a, float b) { return pos + (f * a + s * b) * size; };
    auto J = [&](J3 j) { V2 p = P(j.a, j.b); return V4{ p.x, p.y, j.c * size, 0 }; };
    // Slow breathing: barely visible on its own, but it's what stops it reading as a statue.
    float breath = 1 + 0.018f * std::sin(time * 1.7f + pos.x * 0.01f);
    auto B = [&](J3 j) { V4 v = J(j); v.z *= breath; return v; };
    CatU u;
    for (int i = 0; i < 4; ++i) u.spine[i] = B(spine[i]);
    u.head = J(head);
    V2 hd = f.rotated(look);
    u.headDir[0] = hd.x; u.headDir[1] = hd.y;
    V2 so = V2(5, 9) + V2(10, 18) * lift;
    u.shadowOffset[0] = so.x; u.shadowOffset[1] = so.y;
    // The tail is a chain that bends a bit more with each joint.
    V4 joints[9];
    V2 p = P(tailStart[0], tailStart[1]);
    float a = heading + tailAngle;
    float step = tailLength * size / 8;
    for (int i = 0; i < 9; ++i) {
        float k = float(i) / 8;
        joints[i] = V4{ p.x, p.y, (9.5f - 2.6f * k) * size, 0 };
        a += tailCurl / 8 + std::sin(time * 2.6f + float(i) * 0.7f) * tailWave * (0.3f + k);
        p += V2(std::cos(a), std::sin(a)) * step;
    }
    for (int i = 0; i < 9; ++i) u.tail[i] = joints[i];
    std::vector<V4> pw;
    for (const J3& j : paws) pw.push_back(J(j));
    for (const J3& b : blobs) { V4 v = B(b); v.w = 1; pw.push_back(v); }
    while (pw.size() < 8) pw.push_back(V4{});
    for (int i = 0; i < 8; ++i) u.paws[i] = pw[i];
    u.base = V4{ coat.base.x, coat.base.y, coat.base.z, 1 };
    u.stripe = V4{ coat.stripe.x, coat.stripe.y, coat.stripe.z, 1 };
    u.belly = V4{ coat.belly.x, coat.belly.y, coat.belly.z, 1 };
    u.whitePaws = coat.whitePaws; u.pattern = coat.pattern;
    u.earL = earL; u.earR = earR;
    u.eyesOpen = eyesOpen ? 1.0f : 0.0f;
    // Only as big a quad as this pose needs, shadow included: this shader is expensive per pixel.
    V2 lo(INFINITY, INFINITY), hi(-INFINITY, -INFINITY);
    auto grow = [&](V4 v) {
        if (v.z <= 0) return;
        lo = V2(std::min(lo.x, v.x - v.z), std::min(lo.y, v.y - v.z));
        hi = V2(std::max(hi.x, v.x + v.z), std::max(hi.y, v.y + v.z));
    };
    for (V4 j : joints) grow(j);
    for (V4 j : pw) grow(j);
    for (int i = 0; i < 4; ++i) grow(u.spine[i]);
    grow(V4{ u.head.x, u.head.y, u.head.z * 1.7f, 0 });
    float pad = 34 + 1.7f * so.len();
    V2 c = (lo + hi) * 0.5f, h = (hi - lo) * 0.5f + V2(pad, pad);
    u.center[0] = c.x; u.center[1] = c.y; u.half_[0] = h.x; u.half_[1] = h.y;
    return u;
}

const std::vector<J3> CatPose::tucked = { { 16, -11, 8 }, { 16, 11, 8 }, { -30, -24, 8 }, { -30, 24, 8 } };

// Sitting tall: wide haunches, narrow chest, paws together, tail round to one side.
CatPose CatPose::sitting(V2 pos, float heading, float look, float time) {
    CatPose p;
    p.pos = pos; p.heading = heading;
    p.spine = { { -46, 0, 38 }, { -20, 0, 40 }, { 10, 0, 31 }, { 30, 0, 21 } };
    p.head = { 66, 0, 28 }; p.look = look;
    p.paws = tucked;
    p.tailStart[0] = -60; p.tailStart[1] = 24;
    p.tailAngle = 2.15f; p.tailCurl = -2.1f; p.tailLength = 120;
    p.tailWave = 0.012f + 0.03f * std::pow(std::max(0.0f, std::sin(time * 0.9f)), 6.0f);
    p.blobs = { { -40, -19, 31 }, { -40, 19, 31 }, { 14, -14, 24 }, { 14, 14, 24 } };
    return p;
}

// The loaf: a neat oval with everything tucked in.
CatPose CatPose::loaf(V2 pos, float heading, float look, float, bool eyes) {
    CatPose p;
    p.pos = pos; p.heading = heading;
    p.spine = { { -48, 0, 36 }, { -20, 0, 40 }, { 8, 0, 38 }, { 28, 0, 28 } };
    p.head = { 66, 0, 28 }; p.look = look;
    p.paws = tucked;
    p.tailStart[0] = -68; p.tailStart[1] = 22;
    p.tailAngle = 2.3f; p.tailCurl = -2.5f; p.tailLength = 118; p.tailWave = 0.004f;
    p.blobs = { { -38, -17, 30 }, { -38, 17, 30 }, { 10, -18, 27 }, { 10, 18, 27 } };
    p.eyesOpen = eyes;
    return p;
}

// One foot's position along the body through a stride. In stance it moves backward at exactly the
// speed the body moves forward, so the paw stays planted on the floor. Then it swings ahead.
float CatPose::foot(float phase, float reach) {
    const float stance = 0.62f;
    float p = phase - std::floor(phase);
    if (p < stance) return reach * (1 - 2 * p / stance);
    return -reach + 2 * reach * smooth(0, 1, (p - stance) / (1 - stance));
}

// Walking: a four-beat gait seen from above.
CatPose CatPose::walking(V2 pos, float heading, float cycle, float look, float) {
    const float A = strideReach;
    float lf = foot(cycle, A), rh = foot(cycle + 0.25f, A), rf = foot(cycle + 0.5f, A), lh = foot(cycle + 0.75f, A);
    float sway = std::sin(cycle * 2 * kPi);
    CatPose p;
    p.pos = pos; p.heading = heading;
    p.spine = { { -62, sway * -3.5f, 26 }, { -24, sway * 2, 26 }, { 14, sway * -1.5f, 25 }, { 46, sway * 1.2f, 19 } };
    p.head = { 72, sway * 0.8f, 25 }; p.look = look - sway * 0.035f;
    p.paws = { { 42 + lf, -29, 8.5f }, { 42 + rf, 29, 8.5f }, { -56 + lh, -32, 9 }, { -56 + rh, 32, 9 } };
    p.tailStart[0] = -84; p.tailStart[1] = sway * -2;
    p.tailAngle = kPi + sway * 0.1f; p.tailCurl = 0.75f + sway * 0.18f; p.tailLength = 112; p.tailWave = 0.02f;
    p.blobs = { { -54 + (lh - rh) * 0.14f, -8, 21 }, { -54 + (rh - lh) * 0.14f, 8, 21 },
                { 22 + (lf - rf) * 0.16f, -7, 19 }, { 22 + (rf - lf) * 0.16f, 7, 19 } };
    return p;
}

// Low and long, tail flicking, with one paw or the other thrown forward as it swats.
CatPose CatPose::crouching(V2 pos, float heading, float look, float reach, float reach2, float puff, float wiggle, float) {
    float big = 1 + 0.13f * puff;
    CatPose p;
    p.pos = pos; p.heading = heading;
    p.spine = { { -60, wiggle * 5, 27 * big }, { -24, wiggle * 2, 27 * big }, { 14, 0, 26 * big }, { 42, 0, 21 * big } };
    p.head = { 68 + std::max(reach, reach2) * 9, 0, 25 }; p.look = look;
    p.paws = { { 34 + reach * 84, 22 - reach * 14, 8.5f }, { 34 + reach2 * 84, -22 + reach2 * 14, 8.5f }, { -46, -31, 9 }, { -46, 31, 9 } };
    p.tailStart[0] = -82; p.tailStart[1] = wiggle * 7;
    p.tailAngle = kPi + wiggle * 0.25f; p.tailCurl = -0.7f * (1 - puff); p.tailLength = 112 - 58 * puff; p.tailWave = 0.09f;
    p.blobs = { { -50, -10, 23 * big }, { -50, 10, 23 * big }, { 20, -9, 20 * big }, { 20, 9, 20 * big } };
    return p;
}

// Carried: gone long and limp, with its legs and tail hanging down.
CatPose CatPose::limp(V2 pos, float heading, float time) {
    float sw = std::sin(time * 3);
    CatPose p;
    p.pos = pos; p.heading = heading;
    p.spine = { { -70, 0, 24 }, { -30, 0, 25 }, { 14, 0, 25 }, { 50, 0, 19 } };
    p.head = { 78, 0, 25 }; p.look = sw * 0.12f;
    p.paws = { { 46, -23, 7.5f }, { 46, 23, 7.5f }, { -66, -23, 8 }, { -66, 23, 8 } };
    p.tailStart[0] = -88; p.tailStart[1] = 0;
    p.tailAngle = kPi; p.tailCurl = sw * 0.25f; p.tailLength = 62; p.tailWave = 0.01f;
    p.blobs = { { -60, -8, 20 }, { -60, 8, 20 }, { 24, -8, 19 }, { 24, 8, 19 } };
    return p;
}

// Between two poses of the same cat. Every pose has the same parts, which is what makes this work.
CatPose CatPose::mix(const CatPose& a, const CatPose& b, float k) {
    auto m = [k](float x, float y) { return x + (y - x) * k; };
    auto t3 = [&](J3 x, J3 y) { return J3{ m(x.a, y.a), m(x.b, y.b), m(x.c, y.c) }; };
    CatPose p = a;
    for (size_t i = 0; i < p.spine.size() && i < b.spine.size(); ++i) p.spine[i] = t3(a.spine[i], b.spine[i]);
    p.head = t3(a.head, b.head);
    p.look = m(a.look, b.look);
    for (size_t i = 0; i < p.paws.size() && i < b.paws.size(); ++i) p.paws[i] = t3(a.paws[i], b.paws[i]);
    for (size_t i = 0; i < p.blobs.size() && i < b.blobs.size(); ++i) p.blobs[i] = t3(a.blobs[i], b.blobs[i]);
    p.tailStart[0] = m(a.tailStart[0], b.tailStart[0]); p.tailStart[1] = m(a.tailStart[1], b.tailStart[1]);
    p.tailAngle = m(a.tailAngle, b.tailAngle); p.tailCurl = m(a.tailCurl, b.tailCurl);
    p.tailLength = m(a.tailLength, b.tailLength); p.tailWave = m(a.tailWave, b.tailWave);
    return p;
}

// MARK: - The actor

CatActor::CatActor(Mood mood_, CatCoat coat_) : mood(mood_), coat(coat_), voice(frand(0.94f, 1.08f)) {}

// One cat per clean, with a random mood and coat. Dark coats disappear on the robot's black top,
// so a Rider is always a light one.
std::unique_ptr<CatActor> CatActor::random() {
    return pick(Mood(int(frand(0, float(int(Mood::count)) - 0.001f))));
}
std::unique_ptr<CatActor> CatActor::pick(Mood mood) {
    if (mood == Mood::rider) {
        const CatCoat* coats[] = { &CatCoat::ginger, &CatCoat::silver };
        return std::make_unique<CatActor>(mood, *coats[coin() ? 0 : 1]);
    }
    const CatCoat* coats[] = { &CatCoat::ginger, &CatCoat::tuxedo, &CatCoat::charcoal, &CatCoat::silver };
    return std::make_unique<CatActor>(mood, *coats[int(frand(0, 3.999f))]);
}

void CatActor::say(Sim& sim, int which, float rate, float amp) { if (sim.audio) sim.audio->meow(which, rate * voice, amp); }

// On board it purrs. A Loaf on the floor purrs quietly, until it's been walked into or picked up.
float CatActor::purrLevel() const {
    if (picked) return 0;
    switch (state.kind) {
    case S::riding: return 1;
    case S::loafing: return bumps == 0 && !disturbed ? 0.3f : 0;
    default: return 0;
    }
}

// A cat on board is real weight: the motor labours under it, and stops the moment it's off.
float CatActor::loadOnRobot() const {
    if (picked) return 0;
    return state.kind == S::riding ? 0.32f : 0;
}

void CatActor::set(const State& s) { state = s; stateT = 0; }

// Riding, climbing and hopping are drawn over the robot. So is a cat being carried.
bool CatActor::above() const {
    if (picked || pickK > 0.05f) return true;
    return state.kind == S::climbing || state.kind == S::riding || state.kind == S::hopping;
}

void CatActor::update(Sim& sim, float dt) {
    stateT += dt;
    pickK += ((picked ? 1.0f : 0.0f) - pickK) * std::min(1.0f, dt * 11);
    earFlick *= std::exp(-dt * 7);
    if (sim.t > nextFlick) {
        earFlick = 0.6f;
        nextFlick = sim.t + frand(3, 8);
    }
    if (picked) { easeWalk(0, dt); return; }

    if (over(sim)) {
        switch (state.kind) {
        case S::waiting: set(S::gone); break;
        // Out of sight, it just stays there.
        case S::cowering: set(S::gone); break;
        case S::gone: case S::hopping: break;
        case S::walking: if (state.then != Next::vanish) leave(sim, 190); break;
        case S::riding: case S::climbing: hopOff(sim); break;
        default: leave(sim, 190); break;
        }
    }

    switch (state.kind) {
    case S::waiting: waitToEnter(sim); break;
    case S::gone: break;
    case S::walking: walk(sim, state.to, state.speed, state.then, dt); break;
    case S::sitting: sit(sim, dt); break;
    case S::loafing: loafUpdate(sim, dt); break;
    case S::crouching: crouch(sim, dt); break;
    case S::climbing: climb(sim, state.from, state.fromHeading, dt); break;
    case S::riding: ride(sim, dt); break;
    case S::hopping: hopTo(sim, state.from, state.hopTo, dt); break;
    case S::swatting: swat(sim, dt); break;
    case S::scheming: scheme(sim, dt); break;
    case S::startled: startle(sim, dt); break;
    case S::cowering: cower(sim, dt); break;
    case S::peeking: peek(sim, dt); break;
    }
}

void CatActor::waitToEnter(Sim& sim) {
    switch (mood) {
    case Mood::supervisor: case Mood::coward:
        if (sim.phase != Phase::scanning) return;
        enter(sim, openSpot(sim), 210, Next::sit);
        break;
    case Mood::rider:
        if (sim.phase != Phase::undocking) return;
        enter(sim, sim.pos, 230, Next::mount);
        break;
    case Mood::loaf: case Mood::swatter: {
        if (sim.phase != Phase::cleaning) return;
        Next then = mood == Mood::loaf ? Next::loaf : Next::crouch;
        auto spot = laneSpot(sim);
        enter(sim, spot ? *spot : openSpot(sim), 250, then);
        break;
    }
    case Mood::saboteur:
        if (sim.phase != Phase::cleaning) return;
        if (auto plan = sabotagePlan(sim)) {
            target = plan->item; pushDir = plan->dir; planRow = plan->row;
            enter(sim, plan->spot, 320, Next::scheme);
        } else enter(sim, openSpot(sim), 210, Next::sit);
        break;
    default: break;
    }
}

void CatActor::enter(Sim& sim, V2 target_, float speed, Next then) {
    float off = 150 * size + 60;
    std::pair<float, V2> edges[4] = {
        { target_.x, V2(-off, target_.y) }, { sim.size.x - target_.x, V2(sim.size.x + off, target_.y) },
        { target_.y, V2(target_.x, -off) }, { sim.size.y - target_.y, V2(target_.x, sim.size.y + off) },
    };
    V2 start = edges[0].second;
    float best = edges[0].first;
    for (auto& e : edges) if (e.first < best) { best = e.first; start = e.second; }
    // Not straight out of the dock's tower.
    if (sim.insideKeepOut(V2(start.x, std::min(start.y, sim.wallMax.y))))
        start.x = sim.dockPos.x + sim.R * 5 * (sim.dockPos.x < sim.size.x / 2 ? 1.0f : -1.0f);
    pos = start;
    heading = std::atan2(target_.y - pos.y, target_.x - pos.x);
    walkK = 1;
    setWalking(target_, speed, then);
}

void CatActor::walk(Sim& sim, V2 target0, float speed, Next then, float dt) {
    V2 tgt = target0;
    switch (then) {
    case Next::mount: {
        // The robot has moved on before the cat got there, so it just watches instead.
        if (!(sim.phase == Phase::undocking || sim.phase == Phase::scanning)) { rest = Rest::sit; set(S::sitting); return; }
        V2 away = (pos - sim.pos).unit();
        tgt = sim.pos + away * (sim.R + 76);
        break;
    }
    case Next::scheme:
        // The file went before the cat got there, or the robot is about to: on to the next one.
        if (target && (!target->onFloor() || target->icon.ingesting || target->grabbed || (target->icon.pos - sim.pos).len() < sim.R + 160)) { plotNext(sim); return; }
        break;
    case Next::loaf: case Next::crouch:
        // The robot got there first, so pick a spot further along its route.
        if ((tgt - sim.pos).len() < sim.R + 150 && sim.phase == Phase::cleaning) {
            if (auto next = laneSpot(sim, sim.pathI + 1)) { setWalking(*next, speed, then); return; }
        }
        break;
    default: break;
    }
    V2 d = tgt - pos;
    // Waits for the robot to stop before it tries to get on.
    if (then == Next::mount && d.len() < 8 && sim.phase != Phase::scanning) { easeWalk(0, dt); return; }
    if (d.len() < (then == Next::vanish ? 14.0f : 8.0f)) { arrive(then, sim); return; }
    stepToward(tgt, speed, then == Next::vanish || speed > 400 ? 8.0f : 3.6f, dt);
    lookTarget = 0;
    look += (lookTarget - look) * (1 - std::exp(-dt * 6));
    keepClear(sim);
}

void CatActor::arrive(Next then, Sim&) {
    switch (then) {
    case Next::sit: rest = Rest::sit; set(S::sitting); break;
    case Next::loaf: rest = Rest::loaf; set(S::loafing); break;
    case Next::crouch: rest = Rest::crouch; set(S::crouching); break;
    case Next::mount: { State st; st.kind = S::climbing; st.from = pos; st.fromHeading = heading; set(st); break; }
    case Next::scheme: rest = Rest::crouch; set(S::scheming); break;
    case Next::hide: rest = Rest::sit; set(S::cowering); break;
    case Next::peek: rest = Rest::crouch; set(S::peeking); break;
    case Next::vanish: set(S::gone); break;
    }
}

void CatActor::stepToward(V2 tgt, float speed, float turn, float dt) {
    V2 d = tgt - pos;
    float err = wrapAngle(std::atan2(d.y, d.x) - heading);
    heading = wrapAngle(heading + clampf(err * 5, -turn, turn) * dt);
    float align = clampf(1 - std::abs(err) / 1.7f, 0.1f, 1);
    easeWalk(1, dt);
    float sp = speed * align * walkK;
    pos += V2(std::cos(heading), std::sin(heading)) * (sp * dt);
    // Feet stay planted: the stride rate comes from the real speed. Turning on the spot still steps.
    cycle += std::max(CatPose::stridesPerSecond(sp / size), std::abs(err) > 0.3f ? 0.9f : 0.0f) * dt;
}

// A cat on the floor never ends up under the robot.
void CatActor::keepClear(Sim& sim) {
    V2 d = pos - sim.pos;
    float l = d.len(), clear = sim.R + 62;
    if (l < clear) pos = sim.pos + d.unit() * clear;
    // Around the dock, not over it.
    if (sim.dockAlpha > 0.5f && sim.insideKeepOut(pos) && pos.y < sim.wallMax.y) {
        V2 o = pos - sim.dockPos;
        float u = o.dot(sim.dockOut), side = o.dot(sim.dockOut.perp());
        float toFront = sim.R * 2 - u, toSide = sim.R * 2.3f - std::abs(side);
        if (toFront < toSide) pos += sim.dockOut * toFront; else pos += sim.dockOut.perp() * (side < 0 ? -toSide : toSide);
    }
}

void CatActor::leave(Sim& sim, float speed) {
    float off = 150 * size + 80;
    std::pair<float, V2> options[4] = {
        { pos.x, V2(-off, pos.y) }, { sim.size.x - pos.x, V2(sim.size.x + off, pos.y) },
        { pos.y, V2(pos.x, -off) }, { sim.size.y - pos.y, V2(pos.x, sim.size.y + off) },
    };
    V2 to = options[0].second;
    float best = options[0].first;
    for (auto& o : options) if (o.first < best) { best = o.first; to = o.second; }
    setWalking(to, speed, Next::vanish);
}

// Bolts away from the robot, then sits at a safe distance to keep an eye on it.
void CatActor::flee(Sim& sim) {
    hasFought = true;
    V2 spot = clampSpot(pos + (pos - sim.pos).unit() * 520, sim);
    if (sim.insideKeepOut(spot) || (spot - sim.pos).len() < sim.R + 260) spot = openSpot(sim);
    setWalking(spot, 600, Next::sit);
}

// Holds still, then turns to catch up, like a real watcher.
void CatActor::watch(Sim& sim, float dt, float limit) {
    float wanted = wrapAngle(std::atan2(sim.pos.y - pos.y, sim.pos.x - pos.x) - heading);
    float held = clampf(wanted, -limit, limit);
    if (std::abs(held - lookTarget) > 0.3f) lookTarget = held;
    look += (lookTarget - look) * (1 - std::exp(-dt * 5.5f));
    // Too far round to follow with its head: shuffles the whole body.
    if (std::abs(wanted) > limit + 0.35f) {
        heading = wrapAngle(heading + (wanted > 0 ? 1.0f : -1.0f) * 1.1f * dt);
        cycle += 0.9f * dt;
        easeWalk(0.3f, dt);
    } else easeWalk(0, dt);
}

void CatActor::sit(Sim& sim, float dt) {
    watch(sim, dt);
    earsBack *= std::exp(-dt * 0.5f);
    if (!spoke && stateT > 1.6f) {
        spoke = true;
        say(sim, 0, 1, 0.5f);
    }
    keepClear(sim);
    // The Coward doesn't wait to see what the robot does, and the dock emptying is far too loud.
    if (mood == Mood::coward && ((pos - sim.pos).len() < sim.R + 520 || (sim.phase == Phase::emptying && sim.phaseT > 0.7f))) { startleNow(sim); return; }
    // The robot's coming this way: gets up and moves, unhurried, but not slowly.
    V2 toCat = pos - sim.pos;
    if (toCat.len() < sim.R + 215 && sim.v > 40 && toCat.unit().dot(sim.fwd()) > 0.25f) {
        float side = toCat.dot(sim.fwd().perp()) >= 0 ? 340.0f : -340.0f;
        V2 spot = clampSpot(pos + sim.fwd().perp() * side, sim);
        if ((spot - sim.pos).len() < sim.R + 200 || sim.insideKeepOut(spot)) spot = clampSpot(pos - sim.fwd().perp() * side, sim);
        // Nowhere better to go, up against a wall: it stays put, and the robot steers around it.
        if ((spot - pos).len() > 80) setWalking(spot, 300, Next::sit);
    }
}

void CatActor::loafUpdate(Sim& sim, float dt) {
    easeWalk(0, dt);
    keepClear(sim);
    look += (0 - look) * (1 - std::exp(-dt * 4));
    // Won't move for a robot. But once it's only chasing the last few files, the cat has had enough.
    if (sim.phase == Phase::hunting) leave(sim, 170);
}

void CatActor::crouch(Sim& sim, float dt) {
    V2 toRobot = sim.pos - pos;
    float l = toRobot.len();
    if (sim.phase != Phase::cleaning && sim.phase != Phase::hunting && sim.phase != Phase::returning) { leave(sim, 220); return; }
    // Always facing its target, ears going flat as it gets close.
    float err = wrapAngle(std::atan2(toRobot.y, toRobot.x) - heading);
    heading = wrapAngle(heading + clampf(err * 6, -4.5f, 4.5f) * dt);
    look += (clampf(err, -0.5f, 0.5f) - look) * (1 - std::exp(-dt * 8));
    float close = 1 - smooth(sim.R + 170, sim.R + 400, l);
    earsBack += (close - earsBack) * (1 - std::exp(-dt * 7));
    wiggle += ((close > 0.3f ? 1.0f : 0.0f) - wiggle) * (1 - std::exp(-dt * 6));
    if (!growled && close > 0.25f) { growled = true; if (sim.audio) sim.audio->growl(1.3f); }
    // Waited long enough: creeps closer, low to the ground.
    if (stateT > 3 && l > sim.R + 100 && std::abs(err) < 0.8f) {
        const float sp = 130;
        pos += V2(std::cos(heading), std::sin(heading)) * (sp * dt);
        cycle += CatPose::stridesPerSecond(sp / size) * dt;
        easeWalk(0.3f, dt);
    } else { easeWalk(0, dt); if (std::abs(err) > 0.5f) cycle += 0.9f * dt; }
    // Gave up waiting altogether.
    if (stateT > 26) leave(sim, 300);
}

// The fight. Side-on, it hits the robot in flurries, backs off with its tail up to stare it
// down, and goes back in. The robot just stops and takes it, until it twitches and the cat runs.
void CatActor::swat(Sim& sim, float dt) {
    float t = stateT;
    V2 toCat = (pos - sim.pos).unit();
    float near_ = sim.R + 84, far_ = sim.R + 142;
    const float each = 0.14f;
    const float firstFrom = 0, firstHits = 4, secondFrom = 1.5f, secondHits = 5;
    float backAt1 = firstHits * each, staredAt1 = backAt1 + 0.85f;
    float backAt2 = secondFrom + secondHits * each, end = backAt2 + 0.85f;
    float dist = near_, stare = 0;
    reach = 0; reach2 = 0;
    auto flurry = [&](float from, float hits) {
        float x = (t - from) / each;
        if (!(x >= 0 && x < hits)) return;
        float i = std::floor(x), k = std::pow(std::sin((x - i) * kPi), 2.0f);
        if (int(i) % 2 == 0) reach = k; else reach2 = k;
        if (x - i >= 0.5f && x - i - dt / each < 0.5f) landHit(sim, toCat);
    };
    flurry(firstFrom, firstHits);
    flurry(secondFrom, secondHits);
    if (t >= backAt1 && t < secondFrom) {
        dist = near_ + (far_ - near_) * (smooth(0, 0.22f, t - backAt1) - smooth(0, 0.14f, t - staredAt1));
        stare = smooth(0, 0.2f, t - backAt1) * (1 - smooth(0, 0.14f, t - staredAt1));
    } else if (t >= backAt2) {
        dist = near_ + (far_ - near_) * smooth(0, 0.22f, t - backAt2);
        stare = smooth(0, 0.2f, t - backAt2);
    }
    // Both times it backs off, it hisses.
    if (hissedStare == 0 && t >= backAt1) { hissedStare = 1; if (sim.audio) sim.audio->hiss(0.8f); }
    if (hissedStare == 1 && t >= backAt2) { hissedStare = 2; if (sim.audio) sim.audio->hiss(0.75f); }
    hop = 0.22f * (bump(t - backAt1) + bump(t - backAt2) + bump(t - staredAt1));
    // The robot twitches, and the cat has had enough.
    if (t >= end - 0.2f && t - dt < end - 0.2f) { if (sim.audio) sim.audio->chirp({ { 392, 0.06f }, { 494, 0.08f } }); sim.shake = std::max(sim.shake, 0.5f); }
    pos = sim.pos + toCat * dist;
    float side = 0.2f + 0.4f * stare;
    float toRobot = std::atan2(-toCat.y, -toCat.x);
    float want = wrapAngle(toRobot + (fightSide > 0 ? side : -side));
    heading = wrapAngle(heading + clampf(wrapAngle(want - heading) * 9, -7, 7) * dt);
    // Body turned away, but its head never leaves the robot.
    look = wrapAngle(toRobot - heading);
    puff += (stare - puff) * (1 - std::exp(-dt * 12));
    earsBack = 1;
    wiggle = 0;
    easeWalk(0, dt);
    if (t > end) {
        hop = 0; puff = 0; reach = 0; reach2 = 0;
        sim.maneuver = Maneuver{ 0.5f, 0.5f, fightSide > 0 ? 1.0f : -1.0f };
        say(sim, 3, 1.15f, 0.7f);
        flee(sim);
    }
}

void CatActor::landHit(Sim& sim, V2 toCat) {
    sim.bumper = 1;
    sim.shake = std::max(sim.shake, 0.55f);
    if (sim.audio) { sim.audio->swat(); sim.audio->chirp({ { 740 + frand(0, 180), 0.04f } }); }
    // Knocks the robot about a bit, and loses some fur doing it.
    sim.pos -= toCat * 2.6f;
    sim.heading = wrapAngle(sim.heading + frand(-0.035f, 0.035f));
    V2 at = sim.pos + toCat * (sim.R + 6);
    V3 c = coat.base;
    for (int i = 0; i < 5; ++i) {
        V2 v = toCat.rotated(frand(-1.1f, 1.1f)) * frand(60, 210);
        sim.spawn(at, v, frand(0.35f, 0.8f), frand(2, 4.2f), V4{ c.x, c.y, c.z, 0.9f }, 0);
    }
}

void CatActor::climb(Sim& sim, V2 from, float fromHeading, float dt) {
    const float T = 1.5f;
    // Looks down first, tests it with a paw, then carefully gets on.
    float k = clampf(stateT / T, 0, 1);
    float move = smooth(0.28f, 1, k);
    V2 seat = sim.pos - sim.fwd() * 8;
    pos = from + (seat - from) * move;
    float toSeat = wrapAngle(std::atan2(seat.y - from.y, seat.x - from.x) - fromHeading);
    heading = wrapAngle(fromHeading + toSeat * smooth(0, 0.3f, k));
    look += ((k < 0.3f ? 0.25f : 0.0f) - look) * (1 - std::exp(-dt * 6));
    rest = Rest::sit;
    walkK = 1 - smooth(0.62f, 1, k);
    if (k > 0.28f && k < 0.95f) cycle += 1.1f * dt;
    size = floorSize + (riderSize - floorSize) * move;
    hop = 0.3f * move;
    if (k >= 1) {
        yawLag = heading;
        lookTarget = 0.8f;
        if (sim.audio) sim.audio->thud(0.08f);
        say(sim, 0, 1, 0.45f);
        set(S::riding);
    }
}

void CatActor::ride(Sim& sim, float dt) {
    // Heading home: it's getting off before the dock.
    if (sim.phase == Phase::returning || sim.phase == Phase::docking) { hopOff(sim); return; }
    easeWalk(0, dt);
    seatOffset = seatOffset * std::exp(-dt * 7);
    size += (riderSize - size) * (1 - std::exp(-dt * 7));
    hop += (0.3f - hop) * (1 - std::exp(-dt * 7));
    pos = sim.pos - sim.fwd() * 8 + seatOffset;
    // Leans late into each turn, looking away from wherever it's going.
    float err = wrapAngle(sim.heading - yawLag);
    yawLag = wrapAngle(yawLag + err * (1 - std::exp(-dt * 2.2f)));
    heading = yawLag;
    if (rest == Rest::loaf) lookTarget = 0;
    else if (std::fmod(stateT, 5.0f) < dt) lookTarget = frand(0.5f, 1) * (coin() ? 1.0f : -1.0f);
    look += (lookTarget - look) * (1 - std::exp(-dt * 2));
}

void CatActor::hopOff(Sim& sim) {
    V2 s = sim.fwd().perp();
    V2 to = sim.pos + s * (sim.R + 95);
    V2 other = sim.pos - s * (sim.R + 95);
    if (sim.insideKeepOut(to) || to != clampSpot(to, sim)) to = other;
    State st; st.kind = S::hopping; st.from = pos; st.hopTo = clampSpot(to, sim);
    set(st);
}

void CatActor::hopTo(Sim& sim, V2 from, V2 to, float dt) {
    const float T = 0.42f;
    float k = clampf(stateT / T, 0, 1);
    pos = from + (to - from) * smooth(0, 1, k);
    hop = 0.3f * (1 - k) + std::sin(k * kPi) * 0.55f;
    size = riderSize + (floorSize - riderSize) * k;
    float want = std::atan2(to.y - from.y, to.x - from.x);
    heading = wrapAngle(heading + clampf(wrapAngle(want - heading) * 8, -6, 6) * dt);
    easeWalk(0.6f, dt);
    if (k >= 1) {
        hop = 0;
        if (sim.audio) sim.audio->thud(0.14f);
        rest = Rest::sit;
        keepClear(sim);
        if (over(sim)) { leave(sim, 190); return; }
        switch (afterHop) {
        case AfterHop::watch: setWalking(openSpot(sim), 190, Next::sit); break;
        case AfterHop::loaf: setWalking(openSpot(sim), 190, Next::loaf); break;
        case AfterHop::home:
            if (home) setWalking(home->spot, 200, home->then);
            else arrive(mood == Mood::loaf ? Next::loaf : Next::sit, sim);
            break;
        case AfterHop::fight:
            rest = Rest::crouch;
            fightSide = coin() ? 1.0f : -1.0f;
            noteUntil = sim.t + 4.5f;
            hissedStare = 0;
            set(S::swatting);
            break;
        }
    }
}

// MARK: - The Saboteur

// A file on the robot's route, far enough ahead for the cat to get there first. The cat crouches
// on the route side of it, so a swipe sends it sliding out of the robot's way.
std::optional<CatActor::Plan> CatActor::sabotagePlan(Sim& sim) {
    if (pushes >= maxPushes || sim.path.size() <= 1) return std::nullopt;
    size_t start = sim.pathI;
    if (start + 1 >= sim.path.size()) return std::nullopt;
    // How far the robot drives before it starts each stretch of its route.
    float routeTo = (sim.path[start] - sim.pos).len();
    for (size_t i = start; i + 1 < sim.path.size(); ++i) {
        V2 a = sim.path[i], b = sim.path[i + 1], seg = b - a;
        float l = seg.len();
        float thisRouteTo = routeTo;
        routeTo += l;
        if (l <= sim.R * 2) continue;
        V2 along = seg / l, across = along.perp();
        // Rows only: the robot turns at the ends, so a file there might never be passed.
        if (std::abs(along.y) >= 0.2f) continue;
        std::vector<Item*> candidates;
        for (Item& it : sim.items) {
            if (!it.onFloor() || it.icon.ingesting || it.grabbed || &it == target) continue;
            V2 d = it.icon.pos - a;
            float tt = d.dot(along);
            if (!(tt > l * 0.15f && tt < l * 0.85f && std::abs(d.dot(across)) < sim.R * 0.9f)) continue;
            // The cat has to get there, and settle, well before the robot does.
            float robotTime = (thisRouteTo + tt) / 330, catTime = distanceToCat(it.icon.pos, sim) / 320;
            if (robotTime > catTime + 1) candidates.push_back(&it);
        }
        std::sort(candidates.begin(), candidates.end(), [&](Item* x, Item* y) {
            return (x->icon.pos - a).dot(along) < (y->icon.pos - a).dot(along);
        });
        for (Item* it : candidates) {
            float side = (it->icon.pos - a).dot(across);
            float signs[2] = { side >= 0 ? 1.0f : -1.0f, side >= 0 ? -1.0f : 1.0f };
            for (float sign : signs) {
                V2 dir = across * sign;
                V2 spot = it->icon.pos - dir * 80 * size, landing = it->icon.pos + dir * 240;
                // Somewhere the file can actually slide to, with room for the cat beside it.
                if (spot != clampToScreen(spot, sim) || sim.insideKeepOut(spot)) continue;
                if (landing != clampToScreen(landing, sim) || sim.insideKeepOut(landing)) continue;
                return Plan{ it, spot, dir, i };
            }
        }
    }
    return std::nullopt;
}

// Before it's arrived, the cat is as far away as the nearest edge of the screen.
float CatActor::distanceToCat(V2 p, Sim& sim) const {
    if (state.kind == S::waiting) return std::min({ p.x, sim.size.x - p.x, p.y, sim.size.y - p.y }) + 150 * size;
    return (p - pos).len();
}

void CatActor::plotNext(Sim& sim) {
    pushT = -1; reach = 0;
    std::optional<Plan> plan;
    if (sim.phase == Phase::cleaning) plan = sabotagePlan(sim);
    if (plan) {
        target = plan->item; pushDir = plan->dir; planRow = plan->row;
        setWalking(plan->spot, 320, Next::scheme);
    } else {
        // Done, or nothing left to knock over: it sits back to admire its work.
        target = nullptr;
        setWalking(openSpot(sim), 220, Next::sit);
    }
}

// Crouched by a file, eyes on the robot. When it gets close, one swipe sends the file sliding.
void CatActor::scheme(Sim& sim, float dt) {
    Item* t = target;
    if (!t || !t->onFloor() || t->icon.ingesting || t->grabbed || sim.phase != Phase::cleaning) { plotNext(sim); return; }
    V2 toFile = t->icon.pos - pos;
    float want = std::atan2(toFile.y, toFile.x);
    heading = wrapAngle(heading + clampf(wrapAngle(want - heading) * 6, -4, 4) * dt);
    float toRobot = wrapAngle(std::atan2(sim.pos.y - pos.y, sim.pos.x - pos.x) - heading);
    easeWalk(0, dt);
    if (pushT < 0) {
        // Watching the robot come, ready to swipe.
        look += (clampf(toRobot, -0.9f, 0.9f) - look) * (1 - std::exp(-dt * 6));
        earsBack += (0.5f - earsBack) * (1 - std::exp(-dt * 4));
        wiggle += (0.35f - wiggle) * (1 - std::exp(-dt * 4));
        // Swipes once the robot is driving down this row towards the file.
        V2 r = t->icon.pos - sim.pos;
        bool onRow = sim.pathI == planRow + 1;
        if (stateT > 0.3f && onRow && r.len() < sim.R + 290 && r.unit().dot(sim.fwd()) > 0.2f) pushT = 0;
        // The robot has gone past this row, or it's taking far too long: try another file.
        if (sim.pathI > planRow + 1 || stateT > 40) plotNext(sim);
        return;
    }
    // The swipe, then a look straight at the robot, as if nothing happened.
    float before = pushT;
    pushT += dt;
    float k = clampf(pushT / 0.3f, 0, 1);
    reach = std::pow(std::sin(k * kPi), 2.0f);
    wiggle = 0;
    look += (0 - look) * (1 - std::exp(-dt * 10));
    if (before < 0.15f && pushT >= 0.15f) {
        t->icon.vel += pushDir * 1350 + pushDir.perp() * frand(-140, 140);
        t->icon.angV += frand(-6, 6);
        t->icon.agit = std::max(t->icon.agit, 0.35f);
        pushes += 1;
        noteUntil = sim.t + 3;
        if (sim.audio) { sim.audio->tick(); sim.audio->thud(0.06f); }
    }
    if (pushT > 0.3f) { look += (clampf(toRobot, -1.1f, 1.1f) - look) * (1 - std::exp(-dt * 8)); earsBack *= std::exp(-dt * 3); }
    if (pushT > 0.75f) {
        if (pushes == 1) say(sim, 0, 1.1f, 0.4f);
        plotNext(sim);
    }
}

// MARK: - The Coward

CatActor::Hideout CatActor::findHideout(Sim& sim) {
    RectF screen{ 0, 0, sim.size.x, sim.size.y };
    std::vector<std::pair<Hideout, float>> options;
    auto score = [&](const Hideout& h) { return (h.peek - pos).len() - 0.4f * (h.peek - sim.pos).len(); };
    // Under a window, from the nearest edge of it that's on screen.
    std::vector<RectF> windows = g_catWindows ? g_catWindows() : std::vector<RectF>{};
    for (const RectF& w : windows) {
        RectF r = w.intersection(screen);
        if (r.width() < 220 || r.height() < 160) continue;
        V2 c(clampf(pos.x, r.x0, r.x1), clampf(pos.y, r.y0, r.y1));
        std::pair<float, V2> edges[4] = { { std::abs(c.x - r.x0), V2(-1, 0) }, { std::abs(r.x1 - c.x), V2(1, 0) },
                                          { std::abs(c.y - r.y0), V2(0, -1) }, { std::abs(r.y1 - c.y), V2(0, 1) } };
        V2 out = edges[0].second;
        float best = edges[0].first;
        for (auto& e : edges) if (e.first < best) { best = e.first; out = e.second; }
        V2 edge = c;
        if (out.x < 0) edge.x = r.x0; else if (out.x > 0) edge.x = r.x1;
        if (out.y < 0) edge.y = r.y0; else if (out.y > 0) edge.y = r.y1;
        if (out.x != 0) edge.y = clampf(edge.y, r.y0 + 90, r.y1 - 90); else edge.x = clampf(edge.x, r.x0 + 90, r.x1 - 90);
        Hideout h{ r, edge - out * 150 * size, edge - out * 42 * size, out };
        // A peek spot out in the open, not off the screen or in the dock.
        V2 lookAt = edge + out * 40;
        if (lookAt != clampToScreen(lookAt, sim) || sim.insideKeepOut(lookAt)) continue;
        options.push_back({ h, score(h) });
    }
    // Off the edge of the screen. The taskbar counts as an edge too.
    std::pair<RectF, V2> bands[4] = {
        { RectF{ -400, -400, 0, sim.size.y + 400 }, V2(1, 0) },
        { RectF{ sim.size.x, -400, sim.size.x + 400, sim.size.y + 400 }, V2(-1, 0) },
        { RectF{ -400, -400, sim.size.x + 400, sim.wallMin.y }, V2(0, 1) },
        { RectF{ -400, sim.wallMax.y, sim.size.x + 400, sim.wallMax.y + 400 }, V2(0, -1) },
    };
    for (auto& [band, inward] : bands) {
        V2 edge = pos;
        if (inward.x > 0) edge.x = 0; else if (inward.x < 0) edge.x = sim.size.x;
        if (inward.y > 0) edge.y = sim.wallMin.y; else if (inward.y < 0) edge.y = sim.wallMax.y;
        edge = V2(clampf(edge.x, 120, sim.size.x - 120), clampf(edge.y, sim.wallMin.y + 120, sim.wallMax.y - 120));
        if (inward.x > 0) edge.x = 0; else if (inward.x < 0) edge.x = sim.size.x;
        if (inward.y > 0) edge.y = sim.wallMin.y; else if (inward.y < 0) edge.y = sim.wallMax.y;
        if (sim.insideKeepOut(edge + inward * 60)) continue;
        V2 out = inward;
        Hideout h{ band, edge - out * 170 * size, edge - out * 42 * size, out };
        options.push_back({ h, score(h) + 120 });
    }
    auto bestIt = std::min_element(options.begin(), options.end(), [](auto& a, auto& b) { return a.second < b.second; });
    return bestIt->first;
}

// Puffed up, hissing, then gone.
void CatActor::startleNow(Sim& sim) {
    rest = Rest::crouch;
    noteUntil = sim.t + 3;
    if (sim.audio) sim.audio->hiss(0.45f);
    set(S::startled);
}

void CatActor::startle(Sim& sim, float dt) {
    V2 away = pos - sim.pos;
    float want = std::atan2(away.y, away.x);
    heading = wrapAngle(heading + clampf(wrapAngle(want + kPi - heading) * 8, -7, 7) * dt);
    look = 0;
    puff += (1 - puff) * (1 - std::exp(-dt * 14));
    earsBack = 1;
    hop = 0.18f * (stateT < 0.2f ? std::sin(stateT / 0.2f * kPi) : 0);
    easeWalk(0, dt);
    keepClear(sim);
    if (stateT > 0.6f) {
        hop = 0;
        Hideout h = findHideout(sim);
        hideout = h;
        setWalking(h.inside, 560, Next::hide);
    }
}

// Out of sight. Every so often, once the robot is well away, it creeps out for a look.
void CatActor::cower(Sim& sim, float dt) {
    if (!hideout) { startleNow(sim); return; }
    Hideout h = *hideout;
    puff *= std::exp(-dt * 1.5f);
    earsBack *= std::exp(-dt * 0.4f);
    turnTo(std::atan2(h.outward.y, h.outward.x), dt);
    easeWalk(0, dt);
    if (!stillHidden(sim)) return;
    if (stateT > 4 && (h.peek - sim.pos).len() > 700 &&
        (sim.phase == Phase::cleaning || sim.phase == Phase::hunting || sim.phase == Phase::returning))
        setWalking(h.peek, 90, Next::peek);
}

// Just its head out, watching the robot. Back under the moment it comes this way.
void CatActor::peek(Sim& sim, float dt) {
    if (!hideout) { startleNow(sim); return; }
    Hideout h = *hideout;
    puff *= std::exp(-dt * 2);
    turnTo(std::atan2(h.outward.y, h.outward.x), dt);
    float toRobot = wrapAngle(std::atan2(sim.pos.y - pos.y, sim.pos.x - pos.x) - heading);
    look += (clampf(toRobot, -1, 1) - look) * (1 - std::exp(-dt * 5));
    earsBack += (0.6f - earsBack) * (1 - std::exp(-dt * 3));
    easeWalk(0, dt);
    if (!stillHidden(sim)) return;
    V2 r = pos - sim.pos;
    if (r.len() < sim.R + 480 || stateT > 9) setWalking(h.inside, r.len() < sim.R + 480 ? 480.0f : 140.0f, Next::hide);
}

// Windows move and close. If its hiding place has gone, it finds another, fast.
bool CatActor::stillHidden(Sim& sim) {
    checkT += 1.0f / 120;
    if (checkT <= 1.5f || !hideout) return true;
    checkT = 0;
    const Hideout& h = *hideout;
    bool onScreen = h.cover.x0 >= 0 && h.cover.x1 <= sim.size.x && h.cover.y0 >= 0 && h.cover.y1 <= sim.size.y;
    if (!onScreen) return true;
    std::vector<RectF> windows = g_catWindows ? g_catWindows() : std::vector<RectF>{};
    for (const RectF& w : windows) if (w.contains(h.inside)) return true;
    startleNow(sim);
    return false;
}

// MARK: - Choosing spots

V2 CatActor::clampSpot(V2 p, Sim& sim) const {
    const float m = 170;
    return { clampf(p.x, sim.wallMin.x + m, sim.wallMax.x - m), clampf(p.y, sim.wallMin.y + m, sim.wallMax.y - m) };
}

// Somewhere with a view, clear of the robot and its dock.
V2 CatActor::openSpot(Sim& sim) {
    V2 best = clampSpot(sim.pos + V2(0, -420), sim);
    float bestScore = -1;
    for (int i = 0; i < 12; ++i) {
        V2 p = clampSpot(V2(frand(0, sim.size.x), frand(0, sim.size.y)), sim);
        if (sim.insideKeepOut(p)) continue;
        float d = (p - sim.pos).len();
        // Near enough to supervise, but not in the way.
        float score = d < sim.R + 300 ? 0 : 1000 - std::abs(d - 620);
        if (score > bestScore) { bestScore = score; best = p; }
    }
    return best;
}

// A point on the robot's route, ahead of it, that the cat has time to walk to.
std::optional<V2> CatActor::laneSpot(Sim& sim, std::optional<size_t> start) {
    if (sim.path.size() <= 1) return std::nullopt;
    size_t from = start ? *start : std::max(sim.pathI, size_t(float(sim.path.size()) * 0.3f));
    if (from + 1 >= sim.path.size()) return std::nullopt;
    for (size_t i = from; i + 1 < sim.path.size(); ++i) {
        V2 a = sim.path[i], b = sim.path[i + 1];
        if ((b - a).len() <= sim.R * 2.4f) continue;
        V2 p = a + (b - a) * frand(0.35f, 0.65f);
        if (p != clampSpot(p, sim) || sim.insideKeepOut(p) || (p - sim.pos).len() < sim.R + 260) continue;
        return p;
    }
    return std::nullopt;
}

// MARK: - Meeting the robot

// Asked each tick while the robot follows its path. True means the robot should bump and back off.
bool CatActor::robotContact(Sim& sim) {
    if (picked) return false;
    V2 d = pos - sim.pos;
    switch (state.kind) {
    case S::loafing:
        if (!(bumps < 2 && d.len() < sim.R + 74 && d.dot(sim.fwd()) > 0)) return false;
        bumps += 1;
        noteUntil = sim.t + 3;
        eyeOpenUntil = sim.t + 1.6f;
        earFlick = 1;
        if (bumps == 1) say(sim, 2, 0.9f, 0.6f);
        else say(sim, 1, 1, 0.85f);
        return true;
    case S::crouching:
        if (!(d.len() < sim.R + 106 && d.dot(sim.fwd()) > 0)) return false;
        fightSide = coin() ? 1.0f : -1.0f;
        noteUntil = sim.t + 4.5f;
        if (sim.audio) sim.audio->hiss(0.32f);
        set(S::swatting);
        return false;
    default: return false;
    }
}

// Who the robot is steering around, once it knows better than to bump them.
std::optional<float> CatActor::avoid() const {
    if (picked) return std::nullopt;
    switch (state.kind) {
    case S::loafing: return bumps >= 2 ? std::optional<float>(172.0f) : std::nullopt;
    case S::sitting: case S::scheming: return 92.0f + 72;
    default: return std::nullopt;
    }
}

// Bends the robot's aim around the cat. It only changes the route, never what gets collected.
V2 CatActor::steer(V2 aim, Sim& sim) {
    auto r = avoid();
    if (!r || !(sim.phase == Phase::cleaning || sim.phase == Phase::returning)) return aim;
    V2 d = sim.pos - pos;
    float l = d.len();
    if (l >= *r + 120) return aim;
    V2 toAim = (aim - sim.pos).unit(), out = d.unit();
    if (toAim.dot(out) >= 0.2f) return aim;
    V2 tangent = out.perp();
    if (tangent.dot(toAim) < 0) tangent = tangent * -1;
    float w = 1 - clampf((l - *r) / 120, 0, 1);
    V2 dir = toAim * (1 - w) + tangent * w + out * (std::max(0.0f, *r - l) / 30);
    return sim.pos + dir.unit() * 240;
}

// A lane stop under a cat the robot has given up on is skipped. Whatever it missed gets picked up later.
bool CatActor::covers(V2 tgt, Sim& sim) {
    auto r = avoid();
    if (sim.phase != Phase::cleaning || !r) return false;
    return (tgt - pos).len() < *r;
}

// While the Rider is getting on, the robot waits for it.
bool CatActor::holdsRobot(Sim& sim) const {
    if (sim.phaseT >= 10) return false;
    if (state.kind == S::climbing) return true;
    if (state.kind == S::walking && state.then == Next::mount) return true;
    return false;
}

const char* CatActor::note(Sim& sim) const {
    if (sim.t >= noteUntil) return nullptr;
    switch (mood) {
    case Mood::swatter: return "Under attack";
    case Mood::saboteur: return "The cat knocked a file away";
    case Mood::coward: return "The cat ran off to hide";
    default: return "There's a cat in the way";
    }
}

// MARK: - Being picked up

bool CatActor::hit(V2 p, Sim& sim) const {
    switch (state.kind) {
    // A cat on board comes first: anywhere on the robot picks up the cat, not the robot.
    case S::riding: return (p - sim.pos).len() < sim.R;
    case S::sitting: case S::loafing: case S::crouching: case S::scheming: case S::peeking: break;
    case S::walking: if (state.then == Next::vanish || state.then == Next::mount) return false; break;
    default: return false;
    }
    return (p - pos).len() < 88 * size;
}

void CatActor::pickUp(Sim& sim) {
    if (picked) return;
    switch (state.kind) {
    case S::sitting: home = Home{ pos, Next::sit }; break;
    case S::loafing: home = Home{ pos, Next::loaf }; break;
    case S::crouching: home = Home{ pos, Next::crouch }; break;
    case S::scheming: home = Home{ pos, Next::scheme }; pushT = -1; reach = 0; break;
    case S::peeking: if (hideout) home = Home{ hideout->inside, Next::hide }; else home.reset(); break;
    case S::walking: home = Home{ state.to, state.then }; break;
    case S::riding:
        // Lifted off the robot, it's a floor cat again, and it stays wherever it's put.
        home.reset();
        hop = 0; size = floorSize; seatOffset = V2(0, 0);
        set(rest == Rest::loaf ? S::loafing : S::sitting);
        break;
    default: home.reset(); break;
    }
    picked = true;
    disturbed = true;
    lookTarget = 0;
    say(sim, 3, 1, 0.85f);
}

void CatActor::dragTo(V2 p, Sim& sim) {
    V2 d = p - pos;
    // Swings a little as it's carried, then settles.
    heading = wrapAngle(heading + clampf(d.x * 0.0009f, -0.03f, 0.03f));
    pos = V2(clampf(p.x, sim.wallMin.x + 60, sim.wallMax.x - 60), clampf(p.y, sim.wallMin.y + 60, sim.wallMax.y - 60));
}

// Put down, it walks straight back to where it was. Put down on the robot, it depends on the cat.
void CatActor::drop(Sim& sim) {
    if (!picked) return;
    picked = false;
    if (sim.audio) sim.audio->thud(0.1f);
    V2 d = pos - sim.pos;
    if (d.len() < sim.R) {
        bool canRide = phaseIn(sim.phase, { Phase::undocking, Phase::scanning, Phase::cleaning, Phase::hunting }) && sim.robotAlpha > 0.5f;
        if (canRide) {
            switch (mood) {
            case Mood::loaf: board(sim, Rest::loaf); return;
            case Mood::rider: say(sim, 0, 1, 0.45f); board(sim, Rest::sit); return;
            case Mood::supervisor: if (coin()) { board(sim, Rest::sit); return; } break;
            case Mood::swatter:
                if (sim.audio) sim.audio->hiss(0.5f);
                afterHop = AfterHop::fight;
                hopDown(sim);
                return;
            default: break;
            }
        }
        say(sim, 2, 0.92f, 0.5f);
        afterHop = AfterHop::home;
        hopDown(sim);
        return;
    }
    say(sim, 2, 0.92f, 0.5f);
    // Dropped half on the robot's edge: hops clear, rather than being shoved.
    if (d.len() < sim.R + 62) {
        afterHop = AfterHop::home;
        hopDown(sim);
        return;
    }
    if (home && (home->spot - pos).len() > 20) setWalking(home->spot, 200, home->then);
}

// Stays on for the ride, sitting or as a loaf. It still gets off before the dock.
void CatActor::board(Sim& sim, Rest resting) {
    rest = resting;
    afterHop = resting == Rest::loaf ? AfterHop::loaf : AfterHop::watch;
    seatOffset = pos - (sim.pos - sim.fwd() * 8);
    yawLag = heading;
    lookTarget = resting == Rest::loaf ? 0 : 0.8f;
    set(S::riding);
}

void CatActor::hopDown(Sim& sim) {
    V2 d = pos - sim.pos;
    V2 dir = d.len() > 1 ? d.unit() : sim.fwd() * -1;
    V2 to = sim.pos + dir * (sim.R + 78);
    if (sim.insideKeepOut(to) || to != clampToScreen(to, sim)) to = sim.pos - dir * (sim.R + 78);
    State st; st.kind = S::hopping; st.from = pos; st.hopTo = clampToScreen(to, sim);
    set(st);
}

V2 CatActor::clampToScreen(V2 p, Sim& sim) const {
    const float m = 60;
    return { clampf(p.x, sim.wallMin.x + m, sim.wallMax.x - m), clampf(p.y, sim.wallMin.y + m, sim.wallMax.y - m) };
}

// MARK: - Drawing

CatPose CatActor::pose(float t, Sim& sim) const {
    CatPose r;
    switch (rest) {
    case Rest::sit: r = CatPose::sitting(pos, heading, look, t); break;
    case Rest::loaf: r = CatPose::loaf(pos, heading, look, t); break;
    case Rest::crouch: r = CatPose::crouching(pos, heading, look, reach, reach2, puff, wiggle * std::sin(t * 21), t); break;
    }
    CatPose w = CatPose::walking(pos, heading, cycle, look, t);
    CatPose p = CatPose::mix(r, w, smooth(0, 1, walkK));
    if (pickK > 0.001f) p = CatPose::mix(p, CatPose::limp(pos, heading, t), smooth(0, 1, pickK));
    bool riding = state.kind == S::riding || state.kind == S::climbing || state.kind == S::hopping;
    float liftNow = riding ? sim.lift * 0.9f : 0;
    p.lift = std::max(hop, pickK) + liftNow;
    p.size = size * (1 + 0.12f * pickK + (riding ? 0.13f * sim.lift : 0));
    if (state.kind == S::riding) p.pos = sim.pos - sim.fwd() * 8 + seatOffset;
    // Eyes: loaves sleep, unless a robot has just walked into them. Everyone else blinks.
    bool blinking = std::fmod(t + 0.7f, 3.3f) < 0.15f;
    p.eyesOpen = rest == Rest::loaf && walkK < 0.5f && pickK < 0.5f ? t < eyeOpenUntil : !blinking;
    p.earL = earFlick * (int(nextFlick) % 2 == 0 ? 1.0f : 0.0f) - earsBack;
    p.earR = earFlick * (int(nextFlick) % 2 == 0 ? 0.0f : 1.0f) - earsBack;
    return p;
}
