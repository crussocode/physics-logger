// Physics Logger: writes everything needed to rebuild GD physics exactly.
// Output folder: the mod's save directory (open it from the Geode mod page,
// or look in  Geometry Dash/geode/mods/anthony.physics-logger/ ).
//
//   objects.csv        every object once at level start: id, type, position, rotation,
//                      scale, flips, exact hitbox rect, radius, no-touch flag
//   ticks_NNN.csv      one row per physics step of attempt NNN (player state)
//   moving_NNN.csv     objects that moved this step (move triggers), near the player
//   inputs_NNN.csv     button down/up events with the tick they happened on
//   deaths.csv         what killed the player: killer object + both rects
//   events_NNN.csv     every orb/pad/portal/gravity/mode effect: tick, what, player y velocity before/after
//   meta.csv           level start settings (start mode, speed, mini, dual, flipped, platformer)
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <fstream>
#include <unordered_map>

using namespace geode::prelude;

namespace {
struct MoveState { float x, y; bool dis; int cnt; };
struct Logger {
    std::ofstream ticks, moving, inputs, deaths, events;
    std::unordered_map<int, MoveState> last;
    int attempt = 0;
    bool dumpedObjects = false;
    unsigned lastFlushTick = 0;

    static Logger& get() { static Logger l; return l; }

    std::filesystem::path dir() { return std::filesystem::path(Mod::get()->getSaveDir().native()); }

    void flushAll() {
        if (ticks.is_open()) ticks.flush();
        if (moving.is_open()) moving.flush();
        if (inputs.is_open()) inputs.flush();
        if (events.is_open()) events.flush();
        if (deaths.is_open()) deaths.flush();
    }

    void openAttempt() {
        flushAll();
        ticks.close(); moving.close(); inputs.close(); events.close();
        attempt++;
        last.clear();
        auto d = dir();
        ticks.open(d / fmt::format("ticks_{:03}.csv", attempt));
        moving.open(d / fmt::format("moving_{:03}.csv", attempt));
        inputs.open(d / fmt::format("inputs_{:03}.csv", attempt));
        events.open(d / fmt::format("events_{:03}.csv", attempt));
        events << "tick,event,objUid,objId,x,y,yVelBefore,yVelAfter,a,b,c\n";
        ticks << "tick,half,lastTick,levelTime,x,y,yVel,upsideDown,ship,ball,ufo,wave,robot,spider,swing,"
                 "mini,vehicleSize,speed,onGround,onSlope,gravMod,holding,rectX,rectY,rectW,rectH,innerX,innerY,innerW,innerH,"
                 "rot,dashing,dashX,dashY,jumpBuffered,slopeAngle,slopeId,xVel,stateOnGround,goingLeft\n";
        moving << "tick,uid,id,x,y,disabled,enabledGroupsCounter\n";
        inputs << "tick,down,button,player1\n";
        if (!deaths.is_open()) {
            deaths.open(d / "deaths.csv", std::ios::app);
            deaths << "attempt,tick,px,py,prx,pry,prw,prh,objUid,objId,objType,objX,objY,objRot,orx,ory,orw,orh,objRadius\n";
        }
    }
};

unsigned tickOf(GJBaseGameLayer* l) { return l->m_gameState.m_currentProgress; }
}

class $modify(LogBGL, GJBaseGameLayer) {
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        auto pl = PlayLayer::get();
        if (!pl || static_cast<GJBaseGameLayer*>(pl) != this) return;
        auto& L = Logger::get();
        if (!L.ticks.is_open()) return;
        auto p = m_player1;
        if (!p) return;

        unsigned t = tickOf(this);
        auto pos = p->getPosition();
        auto rect = p->getObjectRect();
        bool holding = false;
        auto it = p->m_holdingButtons.find(1);
        if (it != p->m_holdingButtons.end()) holding = it->second;

        L.ticks << t << ',' << isHalfTick << ',' << isLastTick << ',' << m_gameState.m_levelTime << ','
                << pos.x << ',' << pos.y << ',' << p->m_yVelocity << ',' << p->m_isUpsideDown << ','
                << p->m_isShip << ',' << p->m_isBall << ',' << p->m_isBird << ',' << p->m_isDart << ','
                << p->m_isRobot << ',' << p->m_isSpider << ',' << p->m_isSwing << ','
                << (p->m_vehicleSize < 0.99f) << ',' << p->m_vehicleSize << ',' << p->m_playerSpeed << ','
                << p->m_isOnGround << ',' << p->m_isOnSlope << ',' << p->m_gravityMod << ',' << holding << ','
                << rect.origin.x << ',' << rect.origin.y << ',' << rect.size.width << ',' << rect.size.height << ',';
        {
            float isz = 9.f * p->m_vehicleSize;
            auto in = p->getObjectRect(isz, isz);
            L.ticks << in.origin.x << ',' << in.origin.y << ',' << in.size.width << ',' << in.size.height << ','
                    << p->getRotation() << ',' << p->m_isDashing << ',' << p->m_dashX << ',' << p->m_dashY << ','
                    << p->m_jumpBuffered << ',' << p->m_slopeAngle << ',' << p->m_collidingWithSlopeId << ','
                    << p->m_platformerXVelocity << ',' << p->m_stateOnGround << ',' << p->m_isGoingLeft << '\n';
        }

        if (Mod::get()->getSettingValue<bool>("log-moving-objects") && m_objects) {
            float radius = static_cast<float>(Mod::get()->getSettingValue<double>("moving-radius"));
            for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
                if (!obj) continue;
                float ox = obj->getPositionX();
                if (std::abs(ox - pos.x) > radius) {
                    // far away objects are still tracked if they were moving before
                    continue;
                }
                float oy = obj->getPositionY();
                bool dis = obj->m_isDisabled;
                int cnt = obj->m_enabledGroupsCounter;
                auto f = L.last.find(obj->m_uniqueID);
                if (f == L.last.end()) { L.last[obj->m_uniqueID] = {ox, oy, dis, cnt}; continue; }
                auto& m = f->second;
                if (m.x != ox || m.y != oy || m.dis != dis || m.cnt != cnt) {
                    L.moving << t << ',' << obj->m_uniqueID << ',' << obj->m_objectID << ',' << ox << ',' << oy << ','
                             << dis << ',' << cnt << '\n';
                    m = {ox, oy, dis, cnt};
                }
            }
        }
        if (t - L.lastFlushTick >= 240 || t < L.lastFlushTick) { L.flushAll(); L.lastFlushTick = t; }
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        auto pl = PlayLayer::get();
        if (!pl || static_cast<GJBaseGameLayer*>(pl) != this) return;
        auto& L = Logger::get();
        if (L.inputs.is_open()) L.inputs << tickOf(this) << ',' << down << ',' << button << ',' << isPlayer1 << '\n';
    }
};

class $modify(LogPL, PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        auto& L = Logger::get();
        L.attempt = 0;
        L.dumpedObjects = false;
        return PlayLayer::init(level, useReplay, dontCreateObjects);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        auto& L = Logger::get();
        L.openAttempt();
        L.lastFlushTick = 0;

        if (!L.dumpedObjects && m_objects) {
            L.dumpedObjects = true;
            std::ofstream o(L.dir() / "objects.csv");
            o << "uid,id,type,x,y,rot,scaleX,scaleY,flipX,flipY,rectX,rectY,rectW,rectH,radius,noTouch,groups,disabled,"
                 "obb0x,obb0y,obb1x,obb1y,obb2x,obb2y,obb3x,obb3y,slopeDir,"
                 "tTarget,tCenter,tDuration,tEasing,tRate,tMoveX,tMoveY,tLockX,tLockY,tTouch,tSpawn,tActivate,tRotDeg,tTimes360,tUseTarget,tMulti\n";
            for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
                if (!obj) continue;
                auto r = obj->getObjectRect();
                o << obj->m_uniqueID << ',' << obj->m_objectID << ',' << static_cast<int>(obj->m_objectType) << ','
                  << obj->getPositionX() << ',' << obj->getPositionY() << ',' << obj->getRotation() << ','
                  << obj->getScaleX() << ',' << obj->getScaleY() << ',' << obj->isFlipX() << ',' << obj->isFlipY() << ','
                  << r.origin.x << ',' << r.origin.y << ',' << r.size.width << ',' << r.size.height << ','
                  << obj->m_objectRadius << ',' << obj->m_isNoTouch << ',';
                if (obj->m_groups) for (int i = 0; i < obj->m_groupCount && i < 10; i++) o << (i ? ";" : "") << (*obj->m_groups)[i];
                o << ',' << obj->m_isDisabled << ',';
                if (auto box = obj->getOrientedBox()) {
                    for (int i = 0; i < 4; i++) o << box->m_corners[i].x << ',' << box->m_corners[i].y << ',';
                } else {
                    o << "0,0,0,0,0,0,0,0,";
                }
                o << obj->m_slopeDirection << ',';
                if (auto e = typeinfo_cast<EffectGameObject*>(obj)) {
                    o << e->m_targetGroupID << ',' << e->m_centerGroupID << ',' << e->m_duration << ',' << static_cast<int>(e->m_easingType) << ','
                      << e->m_easingRate << ',' << e->m_moveOffset.x << ',' << e->m_moveOffset.y << ',' << e->m_lockToPlayerX << ','
                      << e->m_lockToPlayerY << ',' << e->m_isTouchTriggered << ',' << e->m_isSpawnTriggered << ',' << e->m_activateGroup << ','
                      << e->m_rotationDegrees << ',' << e->m_times360 << ',' << e->m_useMoveTarget << ',' << e->m_isMultiTriggered << '\n';
                } else {
                    o << "0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0\n";
                }
            }
            o.flush();
            if (m_levelSettings) {
                std::ofstream mt(L.dir() / "meta.csv");
                mt << "startMode,startSpeed,startMini,startDual,mirror,platformer,startFlipped\n"
                   << m_levelSettings->m_startMode << ',' << static_cast<int>(m_levelSettings->m_startSpeed) << ','
                   << m_levelSettings->m_startMini << ',' << m_levelSettings->m_startDual << ',' << m_levelSettings->m_mirrorMode << ','
                   << m_levelSettings->m_platformerMode << ',' << m_levelSettings->m_isFlipped << '\n';
            }
            log::info("Physics Logger: dumped {} objects to {}", m_objects->count(), L.dir().string());
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        auto& L = Logger::get();
        if (L.deaths.is_open() && player == m_player1) {
            auto pr = player->getObjectRect();
            auto pp = player->getPosition();
            L.deaths << L.attempt << ',' << tickOf(this) << ',' << pp.x << ',' << pp.y << ','
                     << pr.origin.x << ',' << pr.origin.y << ',' << pr.size.width << ',' << pr.size.height << ',';
            if (object) {
                auto r = object->getObjectRect();
                L.deaths << object->m_uniqueID << ',' << object->m_objectID << ',' << static_cast<int>(object->m_objectType) << ','
                         << object->getPositionX() << ',' << object->getPositionY() << ',' << object->getRotation() << ','
                         << r.origin.x << ',' << r.origin.y << ',' << r.size.width << ',' << r.size.height << ','
                         << object->m_objectRadius << '\n';
            } else {
                L.deaths << "-1,-1,-1,0,0,0,0,0,0,0,0\n";
            }
            L.flushAll();
        }
        PlayLayer::destroyPlayer(player, object);
    }
};


// ---- effect events: exact orb / pad / portal impulses -------------------------------------
namespace {
void logEvent(PlayerObject* self, const char* name, GameObject* obj, double before, double a = 0, double b = 0, double c = 0) {
    auto pl = PlayLayer::get();
    if (!pl || self != pl->m_player1) return;
    auto& L = Logger::get();
    if (!L.events.is_open()) return;
    L.events << tickOf(pl) << ',' << name << ',' << (obj ? obj->m_uniqueID : -1) << ',' << (obj ? obj->m_objectID : -1) << ','
             << self->getPositionX() << ',' << self->getPositionY() << ',' << before << ',' << self->m_yVelocity << ','
             << a << ',' << b << ',' << c << '\n';
}
}

class $modify(LogPlayer, PlayerObject) {
    void ringJump(RingObject* object, bool skipCheck) {
        double before = m_yVelocity;
        PlayerObject::ringJump(object, skipCheck);
        logEvent(this, "ringJump", object, before, skipCheck, m_isDashing, m_isUpsideDown);
    }
    void bumpPlayer(float bumpMod, int objectType, bool noEffects, GameObject* object) {
        double before = m_yVelocity;
        PlayerObject::bumpPlayer(bumpMod, objectType, noEffects, object);
        logEvent(this, "bump", object, before, bumpMod, objectType, m_isUpsideDown);
    }
    void propellPlayer(float yVelocity, bool noEffects, int objectType) {
        double before = m_yVelocity;
        PlayerObject::propellPlayer(yVelocity, noEffects, objectType);
        logEvent(this, "propell", nullptr, before, yVelocity, objectType, m_isUpsideDown);
    }
    void flipGravity(bool flip, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::flipGravity(flip, noEffects);
        logEvent(this, "flipGravity", nullptr, before, flip, noEffects, m_isUpsideDown);
    }
    void togglePlayerScale(bool enable, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::togglePlayerScale(enable, noEffects);
        logEvent(this, "mini", nullptr, before, enable, noEffects, m_vehicleSize);
    }
    void toggleFlyMode(bool enable, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::toggleFlyMode(enable, noEffects);
        logEvent(this, "ship", nullptr, before, enable, noEffects);
    }
    void toggleBirdMode(bool enable, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::toggleBirdMode(enable, noEffects);
        logEvent(this, "ufo", nullptr, before, enable, noEffects);
    }
    void toggleDartMode(bool enable, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::toggleDartMode(enable, noEffects);
        logEvent(this, "wave", nullptr, before, enable, noEffects);
    }
    void toggleRollMode(bool enable, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::toggleRollMode(enable, noEffects);
        logEvent(this, "ball", nullptr, before, enable, noEffects);
    }
    void toggleRobotMode(bool enable, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::toggleRobotMode(enable, noEffects);
        logEvent(this, "robot", nullptr, before, enable, noEffects);
    }
    void toggleSpiderMode(bool enable, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::toggleSpiderMode(enable, noEffects);
        logEvent(this, "spider", nullptr, before, enable, noEffects);
    }
    void toggleSwingMode(bool enable, bool noEffects) {
        double before = m_yVelocity;
        PlayerObject::toggleSwingMode(enable, noEffects);
        logEvent(this, "swing", nullptr, before, enable, noEffects);
    }
};
