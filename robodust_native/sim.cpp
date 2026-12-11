// A port of Sim.swift from RoboDust for macOS by Raufan (github.com/muhraufan/robodust, MIT).
// Kept line for line close to the original, so behaviour can be compared side by side.

#include "sim.h"
#include "cat.h"

#include <random>

namespace {
std::mt19937& showRng() { static std::mt19937 g{ std::random_device{}() }; return g; }
}
float frand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(showRng()); }
bool coin() { return (showRng()() & 1) != 0; }

static bool phaseIn(Phase p, std::initializer_list<Phase> list) {
    for (Phase q : list) if (p == q) return true;
    return false;
}

Item::Item(int index_, const DesktopEntry& e, float labelOffset) : index(index_), entry(e), home(e.center), rest(e.center) {
    float mb = float(std::max<int64_t>(e.bytes, 1)) / 1000000.0f;
    mass = 1 + 5 * clampf(std::log10(1 + mb) / 4, 0, 1);
    ingestTime = 0.42f + 0.22f * (mass - 1);
    icon.pos = e.center;
    icon.seed = float(index) * 1.618f;
    label.pos = e.center + V2(0, labelOffset);
    label.seed = float(index) * 2.414f;
}

Sim::Sim(V2 size_, V2 visibleMin, V2 visibleMax, const std::vector<DesktopEntry>& entries, float labelOffset_)
    : size(size_), wallMin(visibleMin), wallMax(visibleMax), labelOffset(labelOffset_) {
    items.reserve(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        items.emplace_back(int(i), entries[i], labelOffset);
        totalBytes += entries[i].bytes;
    }
    // Docked centre: tower's back rests against the bottom wall.
    float dx = bestDockX(items, size.x);
    dockPos = V2(dx, visibleMax.y - R * 2.08f - 6);
    pos = dockPos;
    heading = -kPi / 2;
    binCapacity = items.size() > 40 ? int(std::ceil(float(items.size()) * 0.55f)) : int(items.size()) + 1;
    particles.reserve(2500);
    speedScale = 1 + std::min(float(items.size()) / 300.0f, 0.45f);
}

Sim::~Sim() = default;

// Puts the dock on the emptiest stretch of the bottom wall, near the middle.
float Sim::bestDockX(const std::vector<Item>& items, float width) {
    float best = width / 2, bestScore = INFINITY;
    float x = 300;
    while (x < width - 300) {
        float score = std::abs(x - width / 2) * 0.002f;
        for (const Item& it : items) if (std::abs(it.home.x - x) < 170) score += 1;
        if (score < bestScore) { bestScore = score; best = x; }
        x += 60;
    }
    return best;
}

int Sim::remaining() const {
    int n = 0;
    for (const Item& it : items) if (!it.isProtected && !it.icon.gone && !it.inBin && !it.inDock) ++n;
    return n;
}

bool Sim::suctionOn() const {
    return phase == Phase::cleaning || phase == Phase::hunting || (phase == Phase::returning && !finishing && remaining() > 0);
}

// MARK: - Step

void Sim::step(float dt) {
    t += dt;
    if (cat) cat->update(*this, dt);
    if (audio) audio->setPurr(cat ? cat->purrLevel() : 0);
    if (paused) {
        brushSpeed *= std::exp(-dt * 6); v = 0; w = 0;
        if (audio) audio->setMotor(0.04f, 0);
        status = "Paused";
        return;
    }
    phaseT += dt;
    if (!phaseIn(phase, { Phase::done, Phase::tidied, Phase::finished })) runTime += dt;
    updatePhase(dt);
    integrateRobot(dt);
    updateItems(dt);
    updateParticles(dt);
    heavy *= std::exp(-dt * 3);
    bumper *= std::exp(-dt * 7);
    shake *= std::exp(-dt * 8);
    bagGlow *= std::exp(-dt * 2);
    if (draining) {
        bagFill = std::max(0.0f, bagFill - dt / 1.4f);
        bagGlow = 1;
        shake = std::max(shake, 0.08f);
        if (bagFill <= 0) {
            draining = false;
            if (audio) {
                audio->setRoar(0);
                if (discarded == CleanMode::del) { audio->thud(0.7f); audio->chirp({ { 392, 0.12f }, { 262, 0.22f } }); }
                else audio->chirp({ { 659, 0.08f }, { 523, 0.16f } });
            }
        }
    }
    ledPulse += dt;
    bool suck = suctionOn();
    brushAngle += brushSpeed * dt;
    lidarAngle += lidarSpeed * dt;
    brushSpeed += ((suck ? 26.0f : 0.0f) * (1 - heavy * 0.7f) - brushSpeed) * std::min(1.0f, dt * 3);
    lidarSpeed += ((phase == Phase::dropping || phase == Phase::done || phase == Phase::tidied ? 0.0f : 16.0f) - lidarSpeed) * std::min(1.0f, dt * 2);
    float level = suck ? 1.0f : (phaseIn(phase, { Phase::undocking, Phase::scanning, Phase::returning, Phase::docking }) ? 0.3f : 0.0f);
    if (audio) audio->setMotor(picked ? level * 0.6f : level, std::max(heavy, cat ? cat->loadOnRobot() : 0.0f));
    battery = clampf(battery - (suck ? 0.0016f : 0.0f) * dt, 0, 1);
    if (phase == Phase::emptying || phase == Phase::done) battery = std::min(1.0f, battery + dt * 0.01f);
}

// MARK: - Phases

void Sim::updatePhase(float dt) {
    switch (phase) {
    case Phase::dropping:
        status = "Setting down";
        dockDrop = std::min(1.0f, phaseT / 0.42f);
        if (phaseT >= 0.42f && phaseT - dt < 0.42f) landDock();
        if (phaseT > 1.3f) {
            if (audio) audio->chirp({ { 659, 0.09f }, { 880, 0.09f }, { 1175, 0.16f } });
            setPhase(Phase::undocking);
        }
        break;
    case Phase::undocking:
        status = wasEmptyingMidRun ? "Back to work" : "Leaving the dock";
        driveRaw(150 * speedScale, 0, dt);
        if ((pos - dockPos).len() > R * 1.9f) {
            if (wasEmptyingMidRun || !firstStop) { wasEmptyingMidRun = false; beginCleaning(); }
            else setPhase(Phase::scanning);
            firstStop = false;
        }
        break;
    case Phase::scanning: {
        status = "Mapping your desktop";
        scanActive = std::min(1.0f, scanActive + dt * 3);
        const float rate = 2.1f;
        bool swept = scanSweep > 2 * kPi;
        driveRaw(0, swept ? 0 : rate, dt);
        float prev = scanSweep;
        if (!swept) scanSweep += rate * dt;
        for (Item& it : items) {
            if (it.seen) continue;
            V2 d = it.icon.pos - pos;
            float a = std::atan2(d.y, d.x) - (-kPi / 2);
            while (a < 0) a += 2 * kPi;
            if (a <= scanSweep && a > prev - 0.001f) {
                it.seen = true; it.ping = 1;
                tickBudget += 0.3f;
            }
        }
        if (tickBudget > 1) { tickBudget = 0; if (audio) audio->tick(); }
        if (scanSweep > 2 * kPi && !(cat && cat->holdsRobot(*this))) {
            for (Item& it : items) if (!it.seen) { it.seen = true; it.ping = 1; }
            if (audio) audio->chirp({ { 880, 0.08f }, { 1319, 0.14f } });
            beginCleaning();
        }
        break;
    }
    case Phase::cleaning: {
        scanActive = std::max(0.0f, scanActive - dt * 2);
        const char* note = cat ? cat->note(*this) : nullptr;
        status = note ? note : (heavy > 0.35f ? "Big file. Straining\xE2\x80\xA6" : "Cleaning");
        followPath(dt);
        if (binCount >= binCapacity && remaining() > 0) { goDock(true); break; }
        if (pathI >= path.size()) {
            if (remaining() == 0) goDock(false);
            else { setPhase(Phase::hunting); huntTarget = nullptr; }
        }
        break;
    }
    case Phase::hunting: {
        const char* note = cat ? cat->note(*this) : nullptr;
        status = note ? note : "Picking up stragglers";
        if (binCount >= binCapacity && remaining() > 0) { goDock(true); break; }
        if (!huntTarget || huntTarget->icon.gone || huntTarget->icon.ingesting) {
            huntTarget = nearestRemaining();
            huntT = 0;
            if (huntTarget) { path = { clampToWalk(huntTarget->icon.pos) }; pathI = 0; }
            else { goDock(false); break; }
        }
        huntT += dt;
        if (huntTarget) {
            path = { clampToWalk(huntTarget->icon.pos) }; pathI = 0;
            // Something wedged out of reach: reel it in from a distance rather than circle forever.
            if (huntT > 7) startIngest(*huntTarget, &Item::icon);
        }
        followPath(dt);
        break;
    }
    case Phase::returning:
        status = finishing ? "Heading home" : "Bin full, heading to the dock";
        led = { 1, 0.68f, 0.2f };
        followPath(dt);
        if (pathI >= path.size()) { setPhase(Phase::docking); if (audio) audio->chirp({ { 740, 0.08f }, { 587, 0.12f } }); }
        break;
    case Phase::docking: {
        status = "Reversing onto the dock";
        float out = std::atan2(dockOut.y, dockOut.x);
        float along = (pos - dockPos).dot(dockOut);
        // Tail points at the dock while far out, straightens as it arrives.
        V2 toDock = dockPos - pos;
        float aimTail = std::atan2(-toDock.y, -toDock.x);
        float want = along > R * 0.7f ? aimTail : out;
        float err = wrapAngle(want - heading);
        if (!dockAligned) {
            driveRaw(0, clampf(err * 3.0f, -2.2f, 2.2f), dt);
            if (std::abs(err) < 0.06f) dockAligned = true;
        } else {
            driveRaw(-clampf(along * 1.5f + 34, 34, 135) * speedScale, clampf(err * 2.6f, -0.9f, 0.9f), dt);
            // Last centimetres: the ramp's guide rails centre it.
            if (along < R * 0.5f) {
                float lateral = (pos - dockPos).dot(dockOut.perp());
                pos -= dockOut.perp() * (lateral * std::min(1.0f, dt * 5));
            }
            if (along <= 0.5f) {
                pos = dockPos; heading = out; v = 0; w = 0;
                dockAligned = false;
                shake = 0.35f;
                if (audio) { audio->thud(0.35f); audio->chirp({ { 523, 0.09f }, { 659, 0.09f }, { 784, 0.09f }, { 1047, 0.2f } }); }
                led = { 0.35f, 1, 0.5f };
                setPhase(Phase::emptying);
                prepareEmptying();
            }
        }
        break;
    }
    case Phase::emptying: {
        status = "Self-emptying";
        bool roarOn = phaseT > 0.7f && phaseT < emptyDuration + 0.7f;
        if (audio) audio->setRoar(roarOn ? 1.0f : 0.0f);
        if (roarOn) { shake = std::max(shake, 0.09f); bagGlow = 1; }
        if (phaseT > 0.7f) flyEmptying(dt);
        if (phaseT > emptyDuration + 1.6f) {
            if (finishing) {
                if (audio) audio->chirp({ { 784, 0.1f }, { 988, 0.1f }, { 1175, 0.1f }, { 1568, 0.3f } });
                setPhase(Phase::done);
                doneFired = true;
                if (mode == CleanMode::tidy) startTidy();
                else if (skipFinalClick) discard(mode);
            } else {
                led = { 0.2f, 0.85f, 1 };
                wasEmptyingMidRun = true;
                if (audio) audio->chirp({ { 659, 0.09f }, { 880, 0.14f } });
                setPhase(Phase::undocking);
            }
        }
        break;
    }
    case Phase::done:
        status = !discarded ? "All clean" : doneStatus();
        break;
    case Phase::tidying:
        status = "Sorting into columns";
        if (phaseT > 3.8f) setPhase(Phase::tidied);
        break;
    case Phase::tidied:
        status = "Tidy-up preview";
        break;
    case Phase::puttingBack:
        status = "Putting everything back";
        if (phaseT > 2.4f && audio) audio->setRoar(0);
        if (phaseT > 3.9f) {
            setPhase(Phase::leaving);
            if (audio) audio->chirp({ { 1047, 0.08f }, { 784, 0.08f }, { 523, 0.14f } });
        }
        break;
    case Phase::leaving: {
        status = "Everything's back";
        float k = clampf(phaseT / 0.5f, 0, 1);
        dockAlpha = 1 - k; robotAlpha = 1 - k;
        if (phaseT > 0.6f) setPhase(Phase::finished);
        break;
    }
    case Phase::finished:
        break;
    }
}

void Sim::landDock() {
    if (audio) audio->thud(1);
    shake = 1;
    // The air it pushes out shoves nearby icons away.
    for (Item& it : items) {
        V2 d = it.icon.pos - (dockPos + dockOut * (-R * 0.5f));
        float l = d.len();
        if (l < R * 3.4f) {
            float k = 1 - l / (R * 3.4f);
            it.icon.vel += d.unit() * (520 * k * k) / it.mass;
            it.icon.angV += rand(-5, 5) * k;
            it.icon.agit = std::max(it.icon.agit, k);
        }
    }
    for (int i = 0; i < 70; ++i) {
        float a = rand(0, 6.283f);
        V2 p = dockPos + V2(std::cos(a) * R * 1.3f, std::sin(a) * R * 1.0f);
        spawn(p, V2(std::cos(a), std::sin(a)) * rand(120, 420), rand(0.3f, 0.8f), rand(1.5f, 4), V4{ 1, 1, 1, 0.3f }, 0);
    }
}

void Sim::beginCleaning() {
    led = { 0.2f, 0.85f, 1 };
    planLanes();
    setPhase(Phase::cleaning);
}

void Sim::goDock(bool mid) {
    finishing = !mid;
    if (!mid) huntTarget = nullptr;
    path = { dockPos + dockOut * (R * 3.0f) };
    pathI = 0;
    setPhase(Phase::returning);
}

Item* Sim::nearestRemaining() {
    Item* best = nullptr;
    float bd = INFINITY;
    for (Item& it : items) {
        if (!it.onFloor() || it.icon.ingesting || it.grabbed) continue;
        float d = (it.icon.pos - pos).len();
        if (d < bd) { bd = d; best = &it; }
    }
    return best;
}

V2 Sim::clampToWalk(V2 p) const {
    return { clampf(p.x, wallMin.x + R + 2, wallMax.x - R - 2), clampf(p.y, wallMin.y + R + 2, wallMax.y - R - 2) };
}

// Lawn-mower rows over where the mess actually is, starting from the nearest end.
void Sim::planLanes() {
    std::vector<V2> live;
    for (Item& it : items) if (it.onFloor()) live.push_back(it.icon.pos);
    path.clear(); pathI = 0;
    if (live.empty()) return;
    float step = R * laneSpacing;
    float lo = INFINITY, hi = -INFINITY;
    for (V2 p : live) { lo = std::min(lo, p.y); hi = std::max(hi, p.y); }
    float minY = std::max(lo, wallMin.y + R + 2);
    float maxY = std::min(hi, wallMax.y - R - 2);
    struct Lane { float y, a, b; };
    std::vector<Lane> lanes;
    float y = minY;
    while (y <= maxY + step * 0.5f) {
        float yy = std::min(y, maxY);
        float bl = INFINITY, bh = -INFINITY;
        for (V2 p : live) if (std::abs(p.y - yy) < step * 0.62f) { bl = std::min(bl, p.x); bh = std::max(bh, p.x); }
        if (bl <= bh) lanes.push_back({ yy, bl - R * 0.5f, bh + R * 0.5f });
        y += step;
    }
    if (!lanes.empty() && std::abs(lanes.front().y - pos.y) > std::abs(lanes.back().y - pos.y)) std::reverse(lanes.begin(), lanes.end());
    float x = pos.x;
    for (const Lane& l : lanes) {
        float near_ = std::abs(l.a - x) < std::abs(l.b - x) ? l.a : l.b;
        float far_ = near_ == l.a ? l.b : l.a;
        // A row that crosses the dock goes around it, rather than pressing against it until it times out.
        float sideL = dockPos.x - R * 2.35f, sideR = dockPos.x + R * 2.35f;
        bool crossesDock = insideKeepOut(V2(dockPos.x, l.y)) && std::min(near_, far_) < sideL && std::max(near_, far_) > sideR;
        std::vector<V2> stops = { V2(near_, l.y), V2(far_, l.y) };
        if (crossesDock) {
            float first = near_ < far_ ? sideL : sideR, second = near_ < far_ ? sideR : sideL;
            float over = dockPos.y + dockOut.y * R * 2.2f;
            stops = { V2(near_, l.y), V2(first, l.y), V2(first, over), V2(second, over), V2(second, l.y), V2(far_, l.y) };
        }
        for (V2 p : stops) {
            V2 q = clampToWalk(p);
            if (!insideKeepOut(q)) path.push_back(q);
        }
        x = far_;
    }
    waypointT = 0;
}

bool Sim::insideKeepOut(V2 p) const {
    V2 d = p - dockPos;
    float u = d.dot(dockOut), s = std::abs(d.dot(dockOut.perp()));
    return u < R * 2.0f && s < R * 2.3f;
}

// Slides the robot along the dock's outline so it never drives over it.
void Sim::pushOutOfDock() {
    if (!insideKeepOut(pos)) return;
    V2 d = pos - dockPos;
    float u = d.dot(dockOut), s = d.dot(dockOut.perp());
    float toFront = R * 2.0f - u, toSide = R * 2.3f - std::abs(s);
    if (toFront < toSide) pos += dockOut * toFront;
    else pos += dockOut.perp() * (s < 0 ? -toSide : toSide);
}

// MARK: - Motion

void Sim::followPath(float dt) {
    if (pathI >= path.size()) { driveRaw(0, 0, dt); return; }
    if (cat && cat->fighting()) { driveRaw(0, 0, dt); return; }
    // Mouse in the way: bump, back off, swing round, like a real one meeting a foot.
    if (maneuver) {
        Maneuver m = *maneuver;
        driveRaw(m.reverse > 0 ? -110.0f : 0.0f, m.reverse > 0 ? 0.0f : m.dir * 2.6f, dt);
        if (m.reverse > 0) m.reverse -= dt; else m.turn -= dt;
        if (m.turn > 0) maneuver = m; else maneuver.reset();
        return;
    }
    if (mouse) {
        V2 d = *mouse - pos;
        float l = d.len();
        if (l < R + 20 && d.dot(fwd()) > 0 && t - lastBump > 1.2f) {
            lastBump = t;
            bumper = 1;
            if (audio) { audio->thud(0.3f); audio->chirp({ { 494, 0.07f }, { 392, 0.09f } }); }
            maneuver = Maneuver{ 0.32f, 0.45f, d.dot(side()) > 0 ? -1.0f : 1.0f };
            return;
        }
    }
    if (cat && t - lastBump > 1.2f && cat->robotContact(*this)) {
        lastBump = t;
        bumper = 1;
        if (audio) { audio->thud(0.3f); audio->chirp({ { 494, 0.07f }, { 392, 0.09f } }); }
        maneuver = Maneuver{ 0.34f, 0.5f, (cat->pos - pos).dot(side()) > 0 ? -1.0f : 1.0f };
        return;
    }
    V2 target = path[pathI];
    waypointT += dt;
    float reach = (pathI == path.size() - 1 ? R * 0.28f : R * 0.45f) * std::max(1.0f, speedScale);
    if ((target - pos).len() < reach || waypointT > 14 || (cat && cat->covers(target, *this))) {
        pathI += 1; waypointT = 0;
        if (pathI >= path.size()) return;
        target = path[pathI];
    }
    // Carrot: blend towards the next waypoint when close, which rounds the corners.
    V2 toT = target - pos;
    V2 aim = target;
    if (pathI + 1 < path.size() && toT.len() < R * 1.4f) {
        float k = 1 - toT.len() / (R * 1.4f);
        aim = target + (path[pathI + 1] - target).unit() * (R * 0.9f * k);
    }
    if (cat) aim = cat->steer(aim, *this);
    float err = wrapAngle(std::atan2(aim.y - pos.y, aim.x - pos.x) - heading);
    float wCmd = clampf(err * 4.2f * speedScale, -3.1f * speedScale, 3.1f * speedScale);
    float align = clampf(1 - std::abs(err) / 1.15f, 0, 1);
    float vCmd = 360 * align * align;
    if (swallowing > 0) vCmd *= std::max(0.38f, 1 - 0.22f * float(swallowing));
    if (pathI == path.size() - 1) vCmd = std::min(vCmd, std::max(70.0f, toT.len() * 2.2f));
    // Eases off before a corner: a fast robot can otherwise overshoot and circle the waypoint.
    else vCmd = std::min(vCmd, 170 + toT.len() * 2.2f);
    vCmd *= 1 - 0.68f * clampf(heavy, 0, 1);
    driveRaw(vCmd * speedScale, wCmd, dt);
}

void Sim::driveRaw(float vCmd, float wCmd, float dt) {
    float a = 720 * speedScale;
    v += clampf(vCmd - v, -a * dt, a * dt);
    float aw = 12 * speedScale;
    w += clampf(wCmd - w, -aw * dt, aw * dt);
}

void Sim::integrateRobot(float dt) {
    if (picked) { v = 0; w = 0; return; }
    heading = wrapAngle(heading + w * dt);
    pos += fwd() * (v * dt);
    distance += std::abs(v * dt);
    // Walls: bumper compresses, a small knock.
    V2 walled = clampToWalk(pos);
    if (phase == Phase::cleaning || phase == Phase::hunting || phase == Phase::returning) {
        if ((walled - pos).len() > 0.3f) {
            if (t - lastBump > 0.9f && std::abs(v) > 90) {
                lastBump = t; bumper = 0.8f; if (audio) audio->thud(0.16f); v *= 0.4f;
            }
            pos = walled;
        }
        pushOutOfDock();
    }
    if (trail.empty() || (pos - trail.back()).len() > 26) {
        trail.push_back(pos);
        if (trail.size() > 1600) trail.erase(trail.begin(), trail.begin() + 200);
    }
}

// MARK: - Items

void Sim::startIngest(Item& it, Body Item::* kp) {
    Body& b = it.*kp;
    if (b.ingesting || it.isProtected) return;
    b.ingesting = true;
    b.pull = 0.001f;
    if (kp == &Item::icon) {
        if (it.labelAttached) detachLabel(it);
        if (audio) audio->ingest(it.mass);
        if (it.mass > 3.4f) clogEvents += 1;
        V3 c = it.color;
        int n = 6 + int(it.mass * 4);
        for (int i = 0; i < n; ++i) {
            V2 dir = (intake() - it.icon.pos).unit().rotated(rand(-1.2f, 1.2f));
            spawn(it.icon.pos + V2(rand(-24, 24), rand(-24, 24)), dir * rand(80, 300), rand(0.2f, 0.5f), rand(2, 5), V4{ c.x, c.y, c.z, 0.95f }, 1);
        }
    }
}

void Sim::detachLabel(Item& it) {
    it.labelAttached = false;
    it.label.pos = it.icon.pos + V2(0, labelOffset).rotated(it.icon.ang);
    it.label.vel = it.icon.vel;
    it.label.ang = it.icon.ang;
    it.label.angV = rand(-5, 5);
}

bool Sim::applyField(Body& b, float mass, bool on, float dt) {
    V2 rel = b.pos - pos;
    V2 f_ = fwd(), s_ = side();
    float f = rel.dot(f_), s = rel.dot(s_);
    V2 toIntake = intake() - b.pos;
    float d = toIntake.len();
    if (on) {
        // Suction: only reaches forward, and falls off fast.
        float reach = R * 2.5f;
        if (d < reach) {
            float k = 1 - d / reach;
            float front = smooth(-R * 0.3f, R * 0.5f, f);
            float accel = 3300 * k * k * (0.2f + 0.8f * front) / mass;
            b.vel += toIntake.unit() * accel * dt;
            b.agit = std::max(b.agit, k * front * 1.15f);
        }
        // Side brushes whirl things across the front of the robot and inwards.
        auto [l, r] = brushCenters();
        std::pair<V2, float> brushes[2] = { { l, -1.0f }, { r, 1.0f } };
        for (auto& [c, sign] : brushes) {
            V2 e = b.pos - c;
            float el = e.len();
            float br = R * 0.62f;
            if (el < br) {
                float k = 1 - el / br;
                V2 tangent = e.unit().perp() * sign;
                b.vel += (tangent * 1300 + (intake() - b.pos).unit() * 800) * k * dt / mass;
                b.angV += sign * 14 * k * dt / mass * 6;
                b.agit = std::max(b.agit, 0.5f + k * 0.5f);
            }
        }
    }
    // Robot body: shoves what it doesn't swallow.
    if (!picked) {
        float l = rel.len();
        float keep = R + 16;
        if (on && f > R * 0.1f && std::abs(s) < R * intakeWidth && l < R + 44) return true;  // into the intake
        if (l < keep) {
            V2 n = rel.unit();
            b.pos = pos + n * keep;
            float vr = (f_ * v).dot(n);
            if (vr > 0) b.vel += n * vr * 1.1f;
            b.angV += n.perp().dot(f_) * v * 0.012f;
            b.agit = std::max(b.agit, 0.5f);
        }
    }
    return false;
}

void Sim::updateItems(float dt) {
    bool on = suctionOn();
    std::vector<int> awake;
    swallowing = 0;
    for (Item& it : items) if (it.icon.ingesting) ++swallowing;
    for (Item& it : items) {
        it.ping = std::max(0.0f, it.ping - dt * 1.3f);
        it.land = std::max(0.0f, it.land - dt * 4);
        if (it.flight != Flight::none) { updateFlight(it, dt); continue; }
        if (it.inBin || it.inDock) continue;
        if (it.isProtected) {
            // Not for collecting: can be nudged by the robot, but always settles back on its spot.
            applyField(it.icon, it.mass, false, dt);
            it.icon.vel += (it.rest - it.icon.pos) * 26 * dt;
            integrate(it.icon, dt, 7, it.mass);
            continue;
        }
        // ICON
        if (!it.icon.gone) {
            if (it.grabbed) {
                it.icon.agit = std::max(it.icon.agit, 0.25f);
            } else if (it.icon.ingesting) {
                advanceIngest(it, &Item::icon, it.ingestTime, dt);
                heavy = std::max(heavy, clampf((it.mass - 1.8f) / 3.2f, 0, 1));
                if (it.mass > 3) shake = std::max(shake, 0.28f * it.mass / 6);
                if (it.icon.gone) {
                    it.inBin = true; binCount += 1; binBytes += it.entry.bytes;
                    collected += 1; collectedBytes += it.entry.bytes;
                    if (it.mass > 3 && audio) audio->chirp({ { 392, 0.05f } });
                }
            } else {
                if (applyField(it.icon, it.mass, on, dt)) startIngest(it, &Item::icon);
                integrate(it.icon, dt, 5.5f, it.mass);
                pushOutOfDockItem(it.icon);
                clampItem(it.icon, 26);
            }
            if (it.icon.agit > 0.02f) awake.push_back(it.index);
        }
        // LABEL
        if (it.labelAttached) {
            if (it.icon.agit > 0.62f + 0.25f * std::sin(it.icon.seed * 13)) detachLabel(it);
        }
        if (!it.labelAttached && !it.label.gone) {
            if (it.label.ingesting) {
                advanceIngest(it, &Item::label, 0.3f, dt);
            } else {
                if (applyField(it.label, 0.32f, on, dt)) startIngest(it, &Item::label);
                if (it.icon.gone) {
                    // Its icon is gone: a label left behind flutters a bit, then gets taken.
                    it.labelLost += dt;
                    if (it.labelLost > 0.8f || (intake() - it.label.pos).len() < R * 2.6f) startIngest(it, &Item::label);
                }
                integrate(it.label, dt, 3.6f, 0.32f);
                it.label.vel += V2(std::sin(t * 7 + it.label.seed), std::cos(t * 5.3f + it.label.seed * 2)) * 60 * it.label.agit * dt;
                clampItem(it.label, 30);
            }
        }
    }
    // Stirred-up icons shoulder each other aside; calm ones keep their exact spot.
    if (awake.size() > 1 && awake.size() < 120) {
        for (size_t ii = 0; ii < awake.size(); ++ii) {
            for (size_t jj = ii + 1; jj < awake.size(); ++jj) {
                Item& a = items[awake[ii]];
                Item& b = items[awake[jj]];
                if (a.icon.ingesting || b.icon.ingesting || a.grabbed || b.grabbed) continue;
                V2 d = b.icon.pos - a.icon.pos;
                float l = d.len();
                if (l < 54 && l > 0.01f) {
                    V2 p = d.unit() * ((54 - l) * 7 * dt);
                    a.icon.pos -= p / a.mass; b.icon.pos += p / b.mass;
                }
            }
        }
    }
}

void Sim::advanceIngest(Item& it, Body Item::* kp, float duration, float dt) {
    Body& b = it.*kp;
    b.pull = std::min(1.0f, b.pull + dt / duration);
    float k = 1 - std::exp(-dt * (2.5f + 9 * b.pull * b.pull));
    b.pos += (intake() - b.pos) * k;
    b.agit = 1;
    b.ang += b.angV * dt;
    if (b.pull >= 1) { b.gone = true; b.ingesting = false; }
}

void Sim::integrate(Body& b, float dt, float damping, float) {
    b.pos += b.vel * dt;
    b.vel *= std::exp(-dt * damping);
    b.ang += b.angV * dt;
    b.angV *= std::exp(-dt * 3.2f);
    // Paper settles flat again, keeping any new position.
    b.ang += (0 - b.ang) * (1 - std::exp(-dt * 0.6f * (1 - b.agit)));
    b.agit = std::max(0.0f, b.agit - dt * 1.7f);
}

void Sim::clampItem(Body& b, float pad) {
    if (b.pos.x < pad) { b.pos.x = pad; b.vel.x = std::abs(b.vel.x) * 0.4f; }
    if (b.pos.x > size.x - pad) { b.pos.x = size.x - pad; b.vel.x = -std::abs(b.vel.x) * 0.4f; }
    if (b.pos.y < wallMin.y + pad) { b.pos.y = wallMin.y + pad; b.vel.y = std::abs(b.vel.y) * 0.4f; }
    if (b.pos.y > wallMax.y - pad) { b.pos.y = wallMax.y - pad; b.vel.y = -std::abs(b.vel.y) * 0.4f; }
}

void Sim::pushOutOfDockItem(Body& b) {
    // Keep icons off the tower so nothing gets lost behind it.
    V2 d = b.pos - dockPos;
    float u = d.dot(dockOut), s = d.dot(dockOut.perp());
    if (u < R * 1.0f && u > -R * 2.3f && std::abs(s) < R * 1.45f) {
        b.pos += dockOut * (R * 1.0f - u);
        b.vel += dockOut * 60;
    }
}

// MARK: - Emptying and putting back

void Sim::prepareEmptying() {
    emptyQueue.clear();
    for (Item& it : items) if (it.inBin) emptyQueue.push_back(&it);
    emptyDuration = clampf(float(emptyQueue.size()) * 0.09f, std::min(2.2f, emptyCap), emptyCap);
    emptyRate = float(emptyQueue.size()) / (emptyDuration * 0.9f);
    emptyAcc = 0;
}

void Sim::flyEmptying(float dt) {
    if (emptyQueue.empty()) return;
    emptyAcc += dt * emptyRate;
    while (emptyAcc >= 1 && !emptyQueue.empty()) {
        Item& it = *emptyQueue.back();
        emptyQueue.pop_back();
        emptyAcc -= 1;
        it.inBin = false;
        it.flight = Flight::toBag;
        it.flightFrom = pos + V2(rand(-18, 18), rand(-18, 18));
        it.flightTo = bagPos() + V2(rand(-R * 0.5f, R * 0.5f), rand(-R * 0.16f, R * 0.16f));
        it.flightT = 0; it.flightDelay = 0; it.flightDur = 0.42f;
        it.flightSpin = rand(-9, 9);
        it.flightScale = 0.34f;
        it.icon.gone = false; it.icon.pos = it.flightFrom; it.icon.pull = 0; it.icon.agit = 0; it.icon.ang = rand(-1, 1); it.icon.ingesting = false;
    }
}

void Sim::updateFlight(Item& it, float dt) {
    if (it.flightDelay > 0) { it.flightDelay -= dt; return; }
    it.flightT = std::min(1.0f, it.flightT + dt / it.flightDur);
    float k = it.flightT;
    float e = it.flight == Flight::toBag ? k * k : 1 - std::pow(1 - k, 3.0f);
    V2 p = it.flightFrom + (it.flightTo - it.flightFrom) * e;
    // Airborne arc, seen from above as a slight sideways bow.
    V2 span = it.flightTo - it.flightFrom;
    V2 bow = span.perp().unit() * (std::sin(k * kPi) * std::min(span.len() * 0.12f, 90.0f) * (it.index % 2 == 0 ? 1.0f : -1.0f));
    p += bow * (it.flight == Flight::toBag ? 0.0f : 1.0f);
    it.icon.pos = p;
    switch (it.flight) {
    case Flight::toBag:
        it.flightScale = 0.34f * (1 - k * 0.65f);
        it.icon.ang += it.flightSpin * dt;
        if (k >= 1) {
            it.flight = Flight::none; it.inDock = true; it.icon.gone = true;
            binCount -= 1; binBytes -= it.entry.bytes;
            bagFill = clampf(bagFill + 1 / float(std::max<size_t>(items.size(), 1)), 0, 1);
            tickBudget += 0.45f;
            if (tickBudget > 1) { tickBudget = 0; if (audio) audio->tick(); }
        }
        break;
    case Flight::toHome:
    case Flight::toTidy:
        it.flightScale = 0.18f + (1 - 0.18f) * smooth(0, 0.8f, k);
        it.icon.ang = it.flightSpin * (1 - e);
        if (k >= 1) {
            it.flight = Flight::none; it.inDock = false; it.inBin = false;
            it.icon.pos = it.flightTo; it.icon.ang = 0; it.icon.vel = V2(0, 0); it.icon.gone = false; it.icon.agit = 0; it.icon.angV = 0;
            it.labelAttached = true; it.label.gone = false; it.label.ingesting = false; it.label.pull = 0; it.labelLost = 0;
            it.flightScale = 1; it.land = 1;
            it.rest = it.flightTo;
            tickBudget += 0.35f;
            if (tickBudget > 1) { tickBudget = 0; if (audio) audio->tick(); }
        }
        break;
    case Flight::none: break;
    }
}

// Fans the same sprites out into columns by kind, against the right edge.
void Sim::startTidy() {
    setPhase(Phase::tidying);
    std::vector<Item*> grouped;
    for (int k = 0; k < int(Kind::count); ++k)
        for (Item& it : items) if (int(it.entry.kind) == k && !it.isProtected) grouped.push_back(&it);
    int rows = std::max(1, int((wallMax.y - wallMin.y - 60) / 104));
    int cols = (int(grouped.size()) + rows - 1) / rows;
    // A very full desktop tightens the columns so that everything stays on screen.
    float pitch = std::min(126.0f, (size.x - 144) / float(std::max(cols - 1, 1)));
    std::vector<std::pair<Item*, V2>> slots;
    for (size_t i = 0; i < grouped.size(); ++i) {
        int col = int(i) / rows, row = int(i) % rows;
        slots.push_back({ grouped[i], V2(size.x - 72 - float(col) * pitch, wallMin.y + 54 + float(row) * 104) });
    }
    launch(slots, true, Flight::toTidy, 3.0f);
    if (audio) audio->setRoar(0);
}

std::string Sim::doneStatus() const {
    std::string tail = realRun ? "" : " (preview)";
    return std::string(discarded == CleanMode::del ? "Deleted" : "Moved to the Recycle Bin") + tail;
}

// The real action finished: anything left alone flies home, then the dock leaves.
void Sim::finishAfterAction(const std::vector<int>& returning) {
    draining = false;
    bagFill = 0;
    if (audio) audio->setRoar(0);
    if (returning.empty()) { setPhase(Phase::leaving); return; }
    std::vector<std::pair<Item*, V2>> slots;
    for (int i : returning) if (i >= 0 && i < int(items.size())) slots.push_back({ &items[i], items[i].home });
    launch(slots, true, Flight::toHome, 1.4f);
    setPhase(Phase::puttingBack);
}

// Drains the bag for the chosen outcome. Only a picture of it: no file is touched.
void Sim::discard(CleanMode choice) {
    if (phase != Phase::done || discarded || !(choice == CleanMode::trash || choice == CleanMode::del)) return;
    discarded = choice;
    draining = true;
    if (audio) audio->setRoar(0.7f);
    status = doneStatus();
}

void Sim::putBack() {
    if (!(phase == Phase::done || phase == Phase::tidied || phase == Phase::tidying)) return;
    draining = false;
    setPhase(Phase::puttingBack);
    led = { 0.5f, 0.75f, 1 };
    std::vector<std::pair<Item*, V2>> slots;
    for (Item& it : items) slots.push_back({ &it, it.home });
    launch(slots, false, Flight::toHome, 2.9f);
    if (audio) audio->setRoar(0.55f);
    bagFill = 0;
}

void Sim::launch(const std::vector<std::pair<Item*, V2>>& slots, bool fromBag, Flight flight, float spread) {
    size_t n = std::max<size_t>(slots.size(), 1);
    for (size_t i = 0; i < slots.size(); ++i) {
        Item& it = *slots[i].first;
        it.flightFrom = fromBag || it.inDock ? bagPos() : it.icon.pos;
        it.flight = flight;
        it.flightTo = slots[i].second;
        it.icon.gone = false; it.icon.ingesting = false; it.icon.pos = it.flightFrom; it.icon.pull = 0; it.icon.agit = 0;
        it.flightT = 0;
        it.flightDelay = spread * 0.72f * float(i) / float(n);
        it.flightDur = 0.75f + rand(0, 0.25f);
        it.flightSpin = rand(-2.5f, 2.5f);
        it.flightScale = 0.18f;
        it.labelAttached = true; it.label.gone = false; it.label.pull = 0; it.label.ingesting = false;
    }
}

// MARK: - Pointer

bool Sim::hitRobot(V2 p) const {
    return (p - pos).len() < R && !phaseIn(phase, { Phase::docking, Phase::emptying, Phase::dropping, Phase::puttingBack, Phase::leaving });
}

Item* Sim::hitItem(V2 p) {
    Item* best = nullptr;
    float bd = 40;
    for (Item& it : items) {
        if (!it.onFloor()) continue;
        float d = (it.icon.pos - p).len();
        if (d < bd) { bd = d; best = &it; }
    }
    return best;
}

void Sim::pickUp() {
    picked = true;
    if (audio) audio->chirp({ { 988, 0.1f }, { 784, 0.1f }, { 988, 0.1f }, { 784, 0.16f } });
    status = "Put me down!";
}

void Sim::dropRobot() {
    picked = false;
    if (audio) audio->thud(0.55f);
    shake = 0.6f;
    pushOutOfDock();
    if (phase == Phase::cleaning) { planLanes(); phaseT = 0; }
}

// MARK: - Particles

void Sim::spawn(V2 p, V2 vel, float life, float size_, V4 color, float chip) {
    if (particles.size() > 2300) particles.erase(particles.begin(), particles.begin() + 100);
    particles.push_back(Particle{ p, vel, life, life, size_, color, chip, rand(0, 6.28f) });
}

void Sim::updateParticles(float dt) {
    bool on = suctionOn();
    // Air the robot is drawing in, visible as a few fast specks.
    if (on && !picked) {
        float rate = 44 * dt;
        float acc = rate + rand(0, 1);
        while (acc >= 1) {
            acc -= 1;
            float a = rand(-1.25f, 1.25f);
            V2 dir = fwd().rotated(a);
            V2 p = pos + dir * (R * rand(1.1f, 1.95f));
            spawn(p, -dir * rand(60, 140), rand(0.25f, 0.5f), rand(0.8f, 2), V4{ 1, 1, 1, 0.34f }, 0);
        }
    }
    V2 in = intake();
    size_t i = 0;
    while (i < particles.size()) {
        Particle& q = particles[i];
        q.life -= dt;
        if (q.life <= 0) { std::swap(particles[i], particles.back()); particles.pop_back(); continue; }
        if (on) {
            V2 d = in - q.pos;
            float l = d.len();
            if (l < R * 3) q.vel += d.unit() * (2800 * (1 - l / (R * 3))) * dt;
            if (l < R * 0.5f) q.life = 0;
        }
        q.vel *= std::exp(-dt * 2.4f);
        q.pos += q.vel * dt;
        q.ang += dt * 9 * q.chip;
        ++i;
    }
}
