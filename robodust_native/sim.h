#pragma once
// The clean itself: robot, dock, the icons it eats and the dust it stirs up. A port of Sim.swift from
// RoboDust for macOS by Raufan (github.com/muhraufan/robodust, MIT). Points, y down, like the original.
// Nothing here touches a file: the items are pictures of files.

#include "rd_math.h"
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

enum class CleanMode : int { tidy = 0, trash = 1, del = 2 };

enum class Phase : int {
    dropping, undocking, scanning, cleaning, hunting, returning, docking, emptying,
    done, tidying, tidied, puttingBack, leaving, finished
};

// Matches Kind in Items.swift; the order is the order Tidy up sorts by.
enum class Kind : int { folder, image, video, document, archive, audio, other, count };

// One moving sheet of paper: an icon, or the label that tears off it.
struct Body {
    V2 pos;
    V2 vel;
    float ang = 0;
    float angV = 0;
    float agit = 0;      // 0 calm ... 1 being tugged hard
    float pull = 0;      // 0...1 through the intake
    bool ingesting = false;
    bool gone = false;
    float seed = 0;
};

enum class Flight { none, toBag, toHome, toTidy };

struct DesktopEntry {
    V2 center;           // icon centre, top-left origin, screen points
    int64_t bytes = 0;
    Kind kind = Kind::other;
};

struct Item {
    int index = 0;
    DesktopEntry entry;
    V2 home;
    float mass = 1;
    float ingestTime = 0.42f;
    V3 color{ 0.6f, 0.6f, 0.6f };
    Body icon;
    Body label;
    bool labelAttached = true;
    float labelLost = 0;
    float ping = 0;
    bool seen = false;
    bool inBin = false;
    bool inDock = false;
    bool grabbed = false;
    Flight flight = Flight::none;
    V2 flightFrom, flightTo;
    float flightT = 0, flightDelay = 0, flightDur = 1;
    float flightScale = 1;
    float flightSpin = 0;
    float land = 0;      // squash pulse on landing
    V2 rest;
    bool isProtected = false;

    Item(int index, const DesktopEntry& e, float labelOffset);
    bool cleared() const { return icon.gone && (label.gone || labelAttached); }
    bool onFloor() const { return !inBin && !inDock && flight == Flight::none && !icon.gone && !isProtected; }
};

struct Particle {
    V2 pos, vel;
    float life, maxLife;
    float size;
    V4 color;
    float chip;
    float ang;
};

struct Note { float freq, dur; };

class SimAudio {
public:
    virtual ~SimAudio() = default;
    virtual void setMotor(float level, float load) = 0;
    virtual void setRoar(float level) = 0;
    virtual void ingest(float mass) = 0;
    virtual void tick() = 0;
    virtual void chirp(std::initializer_list<Note> notes) = 0;
    virtual void thud(float amount) = 0;
    virtual void setPurr(float level) = 0;
    virtual void hiss(float seconds) = 0;
    virtual void growl(float seconds) = 0;
    virtual void meow(int which, float rate, float amp) = 0;
    virtual void swat() = 0;
};

class CatActor;

struct Maneuver { float reverse, turn, dir; };

class Sim {
public:
    // Geometry (points, y down).
    V2 size;
    V2 wallMin, wallMax;
    const float R = 92;
    float speedScale = 1;
    float labelOffset = 32 + 3 + 17;

    // Robot.
    V2 pos;
    float heading = -kPi / 2;
    float v = 0, w = 0;
    float brushAngle = 0, brushSpeed = 0;
    float lidarAngle = 0, lidarSpeed = 0;
    float bumper = 0;
    float lift = 0;
    bool picked = false;
    float shake = 0;
    float heavy = 0;
    V3 led{ 0.2f, 0.85f, 1.0f };
    float ledPulse = 0;

    // Dock.
    V2 dockPos;
    const V2 dockOut{ 0, -1 };   // the way the dock faces
    float dockDrop = 0;
    float dockAlpha = 1;
    float robotAlpha = 1;
    float bagFill = 0;
    float bagGlow = 0;

    // Items and world.
    std::vector<Item> items;
    std::vector<Particle> particles;
    Phase phase = Phase::dropping;
    CleanMode mode = CleanMode::trash;
    bool skipFinalClick = false;
    bool realRun = false;
    std::optional<CleanMode> discarded;
    bool draining = false;
    bool paused = false;
    float t = 0;
    float phaseT = 0;
    float scanSweep = 0;
    float scanActive = 0;
    int binCount = 0;
    int64_t binBytes = 0;
    int collected = 0;
    int64_t collectedBytes = 0;
    int64_t totalBytes = 0;
    int binCapacity = 0;
    float battery = 1;
    float distance = 0;
    float runTime = 0;
    std::string status = "Warming up";
    std::optional<V2> mouse;
    std::vector<V2> trail;
    float lastBump = -10;
    std::optional<Maneuver> maneuver;

    // Path following.
    std::vector<V2> path;
    size_t pathI = 0;
    float waypointT = 0;
    Item* huntTarget = nullptr;
    float huntT = 0;
    bool finishing = false;
    bool wasEmptyingMidRun = false;
    bool firstStop = true;
    int clogEvents = 0;
    bool dockAligned = false;
    int swallowing = 0;

    SimAudio* audio = nullptr;
    SeededRNG rng{ 7 };
    float tickBudget = 0;
    bool doneFired = false;      // set once the run reaches done; read by the app
    std::unique_ptr<CatActor> cat;

    // Emptying.
    float emptyDuration = 3.6f;
    float emptyCap = 5;
    float intakeWidth = 0.98f;
    float laneSpacing = 1.6f;
    std::vector<Item*> emptyQueue;
    float emptyAcc = 0;
    float emptyRate = 1;

    Sim(V2 size, V2 visibleMin, V2 visibleMax, const std::vector<DesktopEntry>& entries, float labelOffset);
    ~Sim();

    static float bestDockX(const std::vector<Item>& items, float width);

    V2 fwd() const { return { std::cos(heading), std::sin(heading) }; }
    V2 side() const { return fwd().perp(); }
    V2 intake() const { return pos + fwd() * (R * 0.80f); }
    std::pair<V2, V2> brushCenters() const {
        V2 a = fwd() * (R * 0.62f);
        return { pos + a + side() * (R * 0.72f), pos + a - side() * (R * 0.72f) };
    }
    int remaining() const;
    bool suctionOn() const;
    V2 bagPos() const { return dockPos - dockOut * (R * 1.5f); }

    float rand(float a = 0, float b = 1) { return a + (b - a) * rng.unit(); }
    void setPhase(Phase p) { phase = p; phaseT = 0; }

    void step(float dt);
    void updatePhase(float dt);
    void landDock();
    void beginCleaning();
    void goDock(bool mid);
    Item* nearestRemaining();
    V2 clampToWalk(V2 p) const;
    void planLanes();
    bool insideKeepOut(V2 p) const;
    void pushOutOfDock();

    void followPath(float dt);
    void driveRaw(float vCmd, float wCmd, float dt);
    void integrateRobot(float dt);

    void startIngest(Item& it, Body Item::* body);
    void detachLabel(Item& it);
    bool applyField(Body& b, float mass, bool on, float dt);
    void updateItems(float dt);
    void advanceIngest(Item& it, Body Item::* body, float duration, float dt);
    void integrate(Body& b, float dt, float damping, float mass);
    void clampItem(Body& b, float pad);
    void pushOutOfDockItem(Body& b);

    void prepareEmptying();
    void flyEmptying(float dt);
    void updateFlight(Item& it, float dt);
    void startTidy();
    std::string doneStatus() const;
    void finishAfterAction(const std::vector<int>& returning);
    void discard(CleanMode choice);
    void putBack();
    void launch(const std::vector<std::pair<Item*, V2>>& slots, bool fromBag, Flight flight, float spread);

    bool hitRobot(V2 p) const;
    Item* hitItem(V2 p);
    void pickUp();
    void dragRobotTo(V2 p) { pos = clampToWalk(p); }
    void dropRobot();

    void spawn(V2 p, V2 vel, float life, float size, V4 color, float chip);
    void updateParticles(float dt);
};
