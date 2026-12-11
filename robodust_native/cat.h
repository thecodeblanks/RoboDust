#pragma once
// The cat in a clean. A port of Cat.swift and CatActor.swift from RoboDust for macOS by Raufan
// (github.com/muhraufan/robodust, MIT). It's only for show: the most it can do is make the robot
// steer around it. Nothing here touches which files get collected.

#include "rd_math.h"
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class Sim;
struct Item;

// What the shader needs to draw one cat. Layout matches CatU in robodust.hlsli.
struct CatU {
    float center[2] = {}, half_[2] = {};
    V4 spine[4] = {};
    V4 head = {};
    float headDir[2] = { 1, 0 }, shadowOffset[2] = { 5, 9 };
    V4 tail[9] = {};
    V4 paws[8] = {};
    V4 base = {}, stripe = {}, belly = {};
    float whitePaws = 0, pattern = 0, alpha = 1, eyesOpen = 1;
    float earL = 0, earR = 0, pad0 = 0, pad1 = 0;
};

// Coats are designed colourways, not attempts at real fur. Pattern 1 is saddle bands, 2 a tuxedo.
struct CatCoat {
    V3 base, stripe, belly;
    float whitePaws, pattern;
    static const CatCoat ginger, tuxedo, charcoal, silver;
};

struct J3 { float a, b, c; };   // along, side, radius

// A pose, seen from directly above: hips, spine, head, paws and tail, relative to the cat's own heading.
struct CatPose {
    V2 pos;
    float heading = 0;
    std::vector<J3> spine;          // hips first
    J3 head{};
    float look = 0;                 // head turn, radians
    std::vector<J3> paws;
    float tailStart[2] = {};
    float tailAngle = 0, tailCurl = 0, tailLength = 120, tailWave = 0;
    float lift = 0;
    bool eyesOpen = true;
    float earL = 0, earR = 0;
    float size = 1;
    std::vector<J3> blobs;          // shoulders and haunches

    CatU uniforms(const CatCoat& coat, float time) const;

    static CatPose sitting(V2 pos, float heading, float look, float time);
    static CatPose loaf(V2 pos, float heading, float look, float time, bool eyes = false);
    static float foot(float phase, float reach);
    static constexpr float strideReach = 25;
    static float stridesPerSecond(float speed) { return speed * 0.62f / (2 * strideReach); }
    static CatPose walking(V2 pos, float heading, float cycle, float look, float time);
    static CatPose crouching(V2 pos, float heading, float look, float reach, float reach2, float puff, float wiggle, float time);
    static CatPose limp(V2 pos, float heading, float time);
    static const std::vector<J3> tucked;
    static CatPose mix(const CatPose& a, const CatPose& b, float k);
};

struct RectF {
    float x0, y0, x1, y1;
    float width() const { return x1 - x0; }
    float height() const { return y1 - y0; }
    bool contains(V2 p) const { return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1; }
    RectF intersection(const RectF& o) const {
        RectF r{ std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1), std::min(y1, o.y1) };
        if (r.x1 < r.x0 || r.y1 < r.y0) return { 0, 0, 0, 0 };
        return r;
    }
};

// Where the other programs' windows are, in stage points. Only their outlines are read.
extern std::function<std::vector<RectF>()> g_catWindows;

class CatActor {
public:
    enum class Mood { supervisor, loaf, rider, swatter, saboteur, coward, count };
    enum class Next { sit, loaf, crouch, mount, scheme, hide, peek, vanish };
    enum class Rest { sit, loaf, crouch };
    enum class S { waiting, walking, sitting, loafing, crouching, climbing, riding, hopping, swatting, scheming, startled, cowering, peeking, gone };
    struct State {
        S kind = S::waiting;
        V2 to; float speed = 0; Next then = Next::sit;     // walking
        V2 from; float fromHeading = 0;                    // climbing, hopping (from)
        V2 hopTo;                                          // hopping
    };
    enum class AfterHop { watch, home, loaf, fight };

    static constexpr float floorSize = 0.85f, riderSize = 0.8f;
    static constexpr int maxPushes = 3;

    Mood mood;
    CatCoat coat;
    State state;
    float stateT = 0;
    V2 pos{ -1000, -1000 };
    float heading = 0;
    Rest rest = Rest::sit;
    float walkK = 0, cycle = 0;
    float look = 0, lookTarget = 0;
    float size = floorSize, hop = 0;
    float reach = 0, reach2 = 0, puff = 0, fightSide = 1, wiggle = 0, earsBack = 0, earFlick = 0;
    float nextFlick = 4;
    float eyeOpenUntil = 0;
    int bumps = 0;
    float noteUntil = 0;
    bool spoke = false, growled = false, disturbed = false, hasFought = false;
    int hissedStare = 0;

    // The Saboteur.
    Item* target = nullptr;
    V2 pushDir;
    int pushes = 0;
    float pushT = -1;
    size_t planRow = 0;
    float yawLag = 0;

    // Being carried.
    bool picked = false;
    float pickK = 0;
    struct Home { V2 spot; Next then; };
    std::optional<Home> home;
    AfterHop afterHop = AfterHop::watch;
    V2 seatOffset;

    // Every cat sounds a little different, even though it's always the same recording.
    const float voice;

    // The Coward.
    struct Hideout { RectF cover; V2 inside, peek, outward; };
    std::optional<Hideout> hideout;
    float checkT = 0;

    CatActor(Mood mood, CatCoat coat);
    static std::unique_ptr<CatActor> random();
    static std::unique_ptr<CatActor> pick(Mood mood);

    void say(Sim& sim, int which, float rate, float amp);
    float purrLevel() const;
    float loadOnRobot() const;
    void set(const State& s);
    void set(S kind) { State st; st.kind = kind; set(st); }
    void setWalking(V2 to, float speed, Next then) { State st; st.kind = S::walking; st.to = to; st.speed = speed; st.then = then; set(st); }
    bool isGone() const { return state.kind == S::gone || state.kind == S::waiting; }
    bool above() const;

    void update(Sim& sim, float dt);
    void waitToEnter(Sim& sim);
    void enter(Sim& sim, V2 target, float speed, Next then);
    void walk(Sim& sim, V2 target0, float speed, Next then, float dt);
    void arrive(Next then, Sim& sim);
    void stepToward(V2 target, float speed, float turn, float dt);
    void easeWalk(float to, float dt) { walkK += (to - walkK) * (1 - std::exp(-dt * 8)); }
    void keepClear(Sim& sim);
    void leave(Sim& sim, float speed);
    void flee(Sim& sim);
    void watch(Sim& sim, float dt, float limit = 1.15f);
    void sit(Sim& sim, float dt);
    void loafUpdate(Sim& sim, float dt);
    void crouch(Sim& sim, float dt);
    void swat(Sim& sim, float dt);
    static float bump(float x) { return x > 0 && x < 0.22f ? std::sin(x / 0.22f * kPi) : 0; }
    void landHit(Sim& sim, V2 toCat);
    void climb(Sim& sim, V2 from, float fromHeading, float dt);
    void ride(Sim& sim, float dt);
    void hopOff(Sim& sim);
    void hopTo(Sim& sim, V2 from, V2 to, float dt);

    struct Plan { Item* item; V2 spot; V2 dir; size_t row; };
    std::optional<Plan> sabotagePlan(Sim& sim);
    float distanceToCat(V2 p, Sim& sim) const;
    void plotNext(Sim& sim);
    void scheme(Sim& sim, float dt);

    Hideout findHideout(Sim& sim);
    void startleNow(Sim& sim);
    void startle(Sim& sim, float dt);
    void cower(Sim& sim, float dt);
    void peek(Sim& sim, float dt);
    void turnTo(float want, float dt) { heading = wrapAngle(heading + clampf(wrapAngle(want - heading) * 5, -4, 4) * dt); }
    bool stillHidden(Sim& sim);

    V2 clampSpot(V2 p, Sim& sim) const;
    V2 openSpot(Sim& sim);
    std::optional<V2> laneSpot(Sim& sim, std::optional<size_t> start = std::nullopt);

    bool robotContact(Sim& sim);
    std::optional<float> avoid() const;
    V2 steer(V2 aim, Sim& sim);
    bool covers(V2 target, Sim& sim);
    bool holdsRobot(Sim& sim) const;
    const char* note(Sim& sim) const;
    bool fighting() const { return state.kind == S::swatting; }

    bool hit(V2 p, Sim& sim) const;
    void pickUp(Sim& sim);
    void dragTo(V2 p, Sim& sim);
    void drop(Sim& sim);
    void board(Sim& sim, Rest resting);
    void hopDown(Sim& sim);
    V2 clampToScreen(V2 p, Sim& sim) const;

    CatPose pose(float t, Sim& sim) const;
};
