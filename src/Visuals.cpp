#include "Visuals.hpp"
#include "Echo.hpp"
#include "Pathfinder.hpp"
#include "Sim.hpp"

#include <algorithm>
#include <deque>

using namespace geode::prelude;

namespace echo::visuals {

    namespace {
        struct Box {
            CCRect r1;
            bool has2 = false;
            CCRect r2;
        };

        std::deque<Box> g_trail;
        Ref<CCDrawNode> g_trailNode;
        Ref<CCDrawNode> g_trajNode;
        Ref<CCDrawNode> g_hitNode;
        PlayLayer* g_owner = nullptr;
        unsigned g_frame = 0;

        CCNode* spaceOf(PlayLayer* pl) {
            if (pl->m_player1 && pl->m_player1->getParent()) {
                return pl->m_player1->getParent();
            }
            return pl->m_objectLayer;
        }

        void attach(PlayLayer* pl, Ref<CCDrawNode>& node, int z) {
            if (g_owner != pl) {
                g_trailNode = nullptr;
                g_trajNode = nullptr;
                g_hitNode = nullptr;
                g_trail.clear();
                g_owner = pl;
            }
            auto parent = spaceOf(pl);
            if (!parent) {
                return;
            }
            if (!node || node->getParent() != parent) {
                if (node) {
                    node->removeFromParent();
                }
                node = Ref<CCDrawNode>(CCDrawNode::create());
                parent->addChild(node, z);
            }
        }

        void drawRect(CCDrawNode* n, CCRect const& r, ccColor4F border) {
            CCPoint v[4] = {
                {r.getMinX(), r.getMinY()}, {r.getMaxX(), r.getMinY()},
                {r.getMaxX(), r.getMaxY()}, {r.getMinX(), r.getMaxY()},
            };
            n->drawPolygon(v, 4, {0.f, 0.f, 0.f, 0.f}, 0.6f, border);
        }
    }

    void clearAll() {
        if (g_trailNode) {
            g_trailNode->clear();
        }
        if (g_trajNode) {
            g_trajNode->clear();
        }
        if (g_hitNode) {
            g_hitNode->clear();
        }
        g_trail.clear();
    }

    // ---------------------------------------------------------------- hitboxes

    namespace {
        void drawQuad(CCDrawNode* n, CCPoint const* v, ccColor4F fill, ccColor4F border) {
            n->drawPolygon(const_cast<CCPoint*>(v), 4, fill, 0.6f, border);
        }

        void drawRectBox(CCDrawNode* n, CCRect const& r, ccColor4F fill, ccColor4F border) {
            CCPoint v[4] = {
                {r.getMinX(), r.getMinY()}, {r.getMaxX(), r.getMinY()},
                {r.getMaxX(), r.getMaxY()}, {r.getMinX(), r.getMaxY()},
            };
            drawQuad(n, v, fill, border);
        }

        // blue = solid, red = hazard, orange = breakable, green = orbs / pads / portals
        bool colorsFor(GameObjectType type, ccColor4F& fill, ccColor4F& border) {
            switch (type) {
                case GameObjectType::Solid:
                case GameObjectType::Slope:
                    border = {0.25f, 0.55f, 1.f, 1.f};
                    fill = {0.25f, 0.55f, 1.f, 0.12f};
                    return true;
                case GameObjectType::Hazard:
                    border = {1.f, 0.2f, 0.2f, 1.f};
                    fill = {1.f, 0.2f, 0.2f, 0.18f};
                    return true;
                case GameObjectType::Breakable:
                    border = {1.f, 0.6f, 0.2f, 1.f};
                    fill = {1.f, 0.6f, 0.2f, 0.12f};
                    return true;
                case GameObjectType::InverseGravityPortal:
                case GameObjectType::NormalGravityPortal:
                case GameObjectType::ShipPortal:
                case GameObjectType::CubePortal:
                case GameObjectType::YellowJumpPad:
                case GameObjectType::PinkJumpPad:
                case GameObjectType::GravityPad:
                case GameObjectType::YellowJumpRing:
                case GameObjectType::PinkJumpRing:
                case GameObjectType::GravityRing:
                case GameObjectType::InverseMirrorPortal:
                case GameObjectType::NormalMirrorPortal:
                case GameObjectType::BallPortal:
                case GameObjectType::RegularSizePortal:
                case GameObjectType::MiniSizePortal:
                case GameObjectType::UfoPortal:
                case GameObjectType::DualPortal:
                case GameObjectType::SoloPortal:
                case GameObjectType::WavePortal:
                case GameObjectType::RobotPortal:
                case GameObjectType::TeleportPortal:
                case GameObjectType::GreenRing:
                case GameObjectType::SpiderPortal:
                case GameObjectType::RedJumpPad:
                case GameObjectType::RedJumpRing:
                case GameObjectType::DropRing:
                case GameObjectType::CustomRing:
                case GameObjectType::DashRing:
                case GameObjectType::GravityDashRing:
                    border = {0.3f, 1.f, 0.4f, 1.f};
                    fill = {0.3f, 1.f, 0.4f, 0.08f};
                    return true;
                default:
                    return false;
            }
        }
    }

    void updateHitboxes(PlayLayer* pl) {
        if (!pl || !pl->m_player1) {
            return;
        }
        if (!cfg::flag("hitboxes")) {
            if (g_hitNode) {
                g_hitNode->clear();
            }
            return;
        }
        attach(pl, g_hitNode, 80);
        if (!g_hitNode || !pl->m_objects) {
            return;
        }
        g_hitNode->clear();

        float const px = pl->m_player1->getPositionX();
        float const reach = CCDirector::get()->getWinSize().width * 1.1f;

        for (auto obj : CCArrayExt<GameObject*>(pl->m_objects)) {
            if (!obj || obj->m_isDisabled || obj->m_isInvisible) {
                // invisible objects still have hitboxes in the game, only skip disabled ones
                if (!obj || obj->m_isDisabled) {
                    continue;
                }
            }
            if (std::abs(obj->getPositionX() - px) > reach) {
                continue;
            }
            ccColor4F fill, border;
            if (!colorsFor(obj->m_objectType, fill, border)) {
                continue;
            }

            if (obj->m_objectRadius > 0.f) {
                g_hitNode->drawCircle(obj->getPosition(), obj->m_objectRadius, fill, 0.6f, border, 16);
                continue;
            }
            if (obj->m_objectType == GameObjectType::Hazard) {
                if (auto box = obj->getOrientedBox()) {
                    CCPoint v[4] = {box->m_corners[0], box->m_corners[1], box->m_corners[2], box->m_corners[3]};
                    drawQuad(g_hitNode, v, fill, border);
                    continue;
                }
            }
            drawRectBox(g_hitNode, obj->getObjectRect(), fill, border);
        }

        // player boxes: outer (red) and the small inner box (green)
        auto drawPlayer = [&](PlayerObject* p) {
            if (!p) {
                return;
            }
            drawRectBox(g_hitNode, p->getObjectRect(), {1.f, 0.f, 0.f, 0.1f}, {1.f, 0.1f, 0.1f, 1.f});
            float inner = p->m_vehicleSize * 9.f;
            drawRectBox(g_hitNode, p->getObjectRect(inner, inner), {0.f, 1.f, 0.f, 0.1f}, {0.2f, 1.f, 0.2f, 1.f});
        };
        drawPlayer(pl->m_player1);
        if (pl->m_gameState.m_isDualMode) {
            drawPlayer(pl->m_player2);
        }
    }

    void updateTrail(PlayLayer* pl) {
        if (!pl || !pl->m_player1) {
            return;
        }
        if (!cfg::flag("hitbox-trail")) {
            if (g_trailNode) {
                g_trailNode->clear();
                g_trail.clear();
            }
            return;
        }
        attach(pl, g_trailNode, 90);
        if (!g_trailNode) {
            return;
        }

        Box b;
        b.r1 = pl->m_player1->getObjectRect();
        if (pl->m_gameState.m_isDualMode && pl->m_player2) {
            b.has2 = true;
            b.r2 = pl->m_player2->getObjectRect();
        }
        g_trail.push_back(b);
        size_t const len = static_cast<size_t>(std::clamp(cfg::number("trail-len", 40.0), 2.0, 400.0));
        while (g_trail.size() > len) {
            g_trail.pop_front();
        }

        g_trailNode->clear();
        float const n = static_cast<float>(g_trail.size());
        float i = 0.f;
        for (auto const& box : g_trail) {
            i += 1.f;
            float a = 0.15f + 0.75f * (i / n);
            drawRect(g_trailNode, box.r1, {0.2f, 0.85f, 1.f, a});
            if (box.has2) {
                drawRect(g_trailNode, box.r2, {1.f, 0.6f, 0.2f, a});
            }
        }
    }

    void updateTrajectory(PlayLayer* pl) {
        if (!cfg::flag("traj")) {
            if (g_trajNode) {
                g_trajNode->clear();
            }
            return;
        }
        auto& s = State::get();
        if (!pl || !pl->m_player1 || sim::running() || Pathfinder::get().active() || s.mode != Mode::Idle || s.stepper
            || pl->m_isPaused || pl->m_levelEndAnimationStarted || pl->m_player1->m_isDead) {
            if (g_trajNode) {
                g_trajNode->clear();
            }
            return;
        }
        // the prediction is a heavy operation: refresh a few times per second only
        if (++g_frame % 4 != 0) {
            return;
        }
        attach(pl, g_trajNode, 95);
        if (!g_trajNode) {
            return;
        }

        uint32_t const len = static_cast<uint32_t>(std::clamp(cfg::number("traj-len", 60.0), 10.0, 240.0));
        double const savedExtra = pl->m_extraDelta;
        bool const holding = pl->m_player1->m_holdingButtons[1];

        sim::setHeld(holding);
        auto snap = sim::capture(pl, 0);
        if (!snap) {
            return;
        }

        auto run = [&](bool hold, ccColor4F color, bool markDeath) {
            sim::restore(pl, snap);
            CCPoint prev = pl->m_player1->getPosition();
            for (uint32_t i = 0; i < len; ++i) {
                sim::tick(pl, hold);
                CCPoint cur = pl->m_player1->getPosition();
                if (sim::died()) {
                    if (markDeath) {
                        g_trajNode->drawDot(cur, 3.f, {1.f, 0.2f, 0.2f, 1.f});
                    }
                    break;
                }
                if (i % 2 == 0) {
                    g_trajNode->drawSegment(prev, cur, 0.7f, color);
                    prev = cur;
                }
                if (sim::completed()) {
                    break;
                }
            }
        };

        g_trajNode->clear();
        run(false, {1.f, 0.35f, 0.35f, 0.9f}, true);   // button released: red
        run(true, {0.35f, 1.f, 0.45f, 0.9f}, true);    // button held: green

        // put everything back exactly like it was
        sim::restore(pl, snap);
        pl->m_extraDelta = savedExtra;
        pl->m_player1->m_holdingButtons[1] = holding;
    }

}
